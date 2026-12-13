// Theme watching follows Omacut (MIT, David Heinemeier Hansson).
#include "theme.h"
#include "safety.h"

#include <algorithm>
#include <cmath>

#include <QColor>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>

Theme::Theme(const QString &directory, QObject *parent, const QString &hyprctl)
    : QObject(parent),
      m_directory(directory.isEmpty() ? QDir::homePath() + "/.local/state/omarchy/current" : directory) {
    m_debounce.setSingleShot(true);
    m_debounce.setInterval(80);
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this, [this] { m_debounce.start(); });
    connect(&m_watcher, &QFileSystemWatcher::fileChanged, this, [this] { m_debounce.start(); });
    connect(&m_debounce, &QTimer::timeout, this, &Theme::reload);

    // Corners follow Hyprland's effective rounding, which themes and personal
    // overrides can both set, so ask hyprctl rather than reading its config.
    // Without Hyprland the corners stay sharp, like Omarchy's default.
    m_hyprctl = !hyprctl.isEmpty() ? hyprctl
              : directory.isEmpty() && !qEnvironmentVariableIsEmpty("HYPRLAND_INSTANCE_SIGNATURE")
                  ? Safety::systemTool("hyprctl") : QString();
    m_roundingTimeout.setSingleShot(true);
    m_roundingTimeout.setInterval(500);
    connect(&m_roundingTimeout, &QTimer::timeout, &m_roundingProcess, &QProcess::kill);
    connect(&m_roundingProcess, &QProcess::errorOccurred, this, [this] { m_roundingTimeout.stop(); });
    connect(&m_roundingProcess, &QProcess::finished, this, [this](int code, QProcess::ExitStatus status) {
        m_roundingTimeout.stop();
        const auto value = QJsonDocument::fromJson(m_roundingProcess.readAllStandardOutput()).object().value("int");
        if (code != 0 || status != QProcess::NormalExit || !value.isDouble() || value.toInt(-1) < 0)
            return;
        if (value.toInt() != m_radius) {
            m_radius = value.toInt();
            emit changed();
        }
    });
    m_roundingPoll.setInterval(1000);
    connect(&m_roundingPoll, &QTimer::timeout, this, &Theme::refreshRounding);
    if (!m_hyprctl.isEmpty())
        m_roundingPoll.start();
    reload();
}

Theme::~Theme() {
    if (m_roundingProcess.state() != QProcess::NotRunning) {
        m_roundingProcess.kill();
        m_roundingProcess.waitForFinished(1000);
    }
}

void Theme::refreshRounding() {
    if (m_hyprctl.isEmpty() || m_roundingProcess.state() != QProcess::NotRunning)
        return;
    m_roundingProcess.start(m_hyprctl, {"-j", "getoption", "decoration:rounding"});
    m_roundingTimeout.start();
}

namespace {
// colors.toml comes from the theme, not from CymtX: read at most 64 KiB of
// it, and only ever take #rrggbb values out of it.
QString readTheme(const QString &path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    return QString::fromUtf8(file.read(64 * 1024));
}

QString themeColour(const QString &text, const QString &key) {
    const QRegularExpression expression(QString(R"re(^\s*%1\s*=\s*["'](#[0-9a-fA-F]{6})["'])re").arg(key),
                                        QRegularExpression::MultilineOption);
    const auto match = expression.match(text);
    return match.hasMatch() ? match.captured(1) : QString();
}
}

namespace {
QString firstColour(const QString &text, std::initializer_list<const char *> keys, const QString &fallback) {
    for (const char *key : keys) {
        const QString c = themeColour(text, key);
        if (!c.isEmpty())
            return c;
    }
    return fallback;
}

double luminance(const QString &hex) {
    const QColor c(hex);
    auto lin = [](double v) { return v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4); };
    return 0.2126 * lin(c.redF()) + 0.7152 * lin(c.greenF()) + 0.0722 * lin(c.blueF());
}

// "dark" or "light": the theme's own word, else what its background says.
QString modeOf(const QString &text, const QString &background) {
    static const QRegularExpression expression(R"re(^\s*mode\s*=\s*["'](dark|light)["'])re",
                                               QRegularExpression::MultilineOption);
    const auto match = expression.match(text);
    return match.hasMatch() ? match.captured(1) : luminance(background) > 0.4 ? "light" : "dark";
}

// What omarchy-theme-list shows for a folder: tokyo-night -> Tokyo Night.
QString displayName(const QString &id) {
    QString out = id;
    for (int i = 0; i < out.size(); ++i)
        if ((i == 0 || out[i - 1] == '-') && out[i].isLower())
            out[i] = out[i].toUpper();
    return out.replace('-', ' ');
}

// A theme folder name that is safe to hand to omarchy-theme-set as one
// argument: no path, no leading dot or dash, no markup.
bool plainId(const QString &id) {
    static const QRegularExpression expression(R"(^[A-Za-z0-9_][A-Za-z0-9 ._-]{0,63}$)");
    return expression.match(id).hasMatch();
}

// omarchy-theme-available: a theme with a `hardware` file is only for the
// machines whose device-tree compatible strings it lists.
bool hardwareMatches(const QString &hardwareFile) {
    QFile list(hardwareFile);
    QFile tree("/sys/firmware/devicetree/base/compatible");
    if (!list.open(QIODevice::ReadOnly) || !tree.open(QIODevice::ReadOnly))
        return false;
    const QList<QByteArray> have = tree.read(4096).split('\0');
    for (const QByteArray &line : list.read(4096).split('\n'))
        if (!line.trimmed().isEmpty() && have.contains(line.trimmed()))
            return true;
    return false;
}
}

QJsonObject Theme::look() const {
    return {{"name", m_name}, {"mode", m_mode}, {"background", m_background},
            {"foreground", m_foreground}, {"accent", m_accent}};
}

QJsonArray Theme::listThemes(const QStringList &roots, const QString &current) {
    QStringList seen;
    QList<QJsonObject> found;
    for (int r = 0; r < roots.size(); ++r) {
        const QDir root(roots[r]);
        const auto entries = root.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
        for (const QFileInfo &entry : entries) {
            const QString id = entry.fileName();
            if (found.size() >= 300 || seen.contains(id) || !plainId(id))
                continue;
            // Only Omarchy's own themes carry hardware files (the user's are
            // offered as they are, like omarchy-theme-list does).
            if (r > 0 && QFileInfo::exists(entry.filePath() + "/hardware") && !hardwareMatches(entry.filePath() + "/hardware"))
                continue;
            seen << id;
            const QString text = readTheme(entry.filePath() + "/colors.toml");
            const QString accent = firstColour(text, {"accent"}, "#FFD60A");
            found << QJsonObject{{"id", id}, {"name", displayName(id)},
                                 {"background", firstColour(text, {"background", "bg"}, "#0a0a0d")},
                                 {"foreground", firstColour(text, {"foreground", "fg"}, "#f4f4f7")},
                                 {"accent", accent}, {"current", id == current}};
        }
    }
    std::sort(found.begin(), found.end(), [](const QJsonObject &a, const QJsonObject &b) {
        return a.value("id").toString().compare(b.value("id").toString(), Qt::CaseInsensitive) < 0;
    });
    QJsonArray out;
    for (const QJsonObject &o : std::as_const(found))
        out.append(o);
    return out;
}

QJsonArray Theme::installed() const {
    QStringList roots = m_roots;
    if (roots.isEmpty()) {
        const QString omarchy = qEnvironmentVariableIsEmpty("OMARCHY_PATH") ? QString("/usr/share/omarchy")
                                                                            : qEnvironmentVariable("OMARCHY_PATH");
        roots << QDir::homePath() + "/.config/omarchy/themes" << omarchy + "/themes";
    }
    return listThemes(roots, m_name);
}

bool Theme::apply(const QString &id) {
    if (!plainId(id) || (m_lastApply.isValid() && m_lastApply.elapsed() < 3000))
        return false;
    bool offered = false;
    for (const QJsonValue &t : installed())
        offered = offered || t.toObject().value("id").toString() == id;
    QString tool = m_tool;
    if (tool.isEmpty()) {
        const QString omarchy = qEnvironmentVariableIsEmpty("OMARCHY_PATH") ? QString("/usr/share/omarchy")
                                                                            : qEnvironmentVariable("OMARCHY_PATH");
        tool = QStandardPaths::findExecutable("omarchy-theme-set", {omarchy + "/bin"});
        if (tool.isEmpty())
            tool = Safety::systemTool("omarchy-theme-set");
    }
    if (!offered || tool.isEmpty())
        return false;
    // One argument, no shell; the theme change outlives CymtX if it closes.
    if (!QProcess::startDetached(tool, {id}))
        return false;
    m_lastApply.start();
    return true;
}

QStringList Theme::readPalette(const QString &path, const QString &accent) {
    const QString text = readTheme(path);
    QStringList out;
    for (const char *key : {"accent", "cyan", "blue", "magenta", "bright_cyan", "foreground"}) {
        const QString c = themeColour(text, key);
        out << (c.isEmpty() ? accent : c);
    }
    return out;
}

QString Theme::readAccent(const QString &path) {
    QFile file(path);
    if (file.open(QIODevice::ReadOnly)) {
        const QRegularExpression expression(R"re(^\s*accent\s*=\s*["'](#[0-9a-fA-F]{6})["'])re",
                                            QRegularExpression::MultilineOption);
        const auto match = expression.match(QString::fromUtf8(file.readAll()));
        if (match.hasMatch())
            return match.captured(1);
    }
    return "#FFD60A";
}

void Theme::reload() {
    refreshRounding();
    const auto paths = m_watcher.files() + m_watcher.directories();
    if (!paths.isEmpty())
        m_watcher.removePaths(paths);

    // A theme switch replaces symlinks and files, so watch the parents too and
    // re-arm after every change. Watching the nearest existing ancestor means
    // installing Omarchy later works without restarting the app.
    QString ancestor = m_directory;
    while (!QFileInfo::exists(ancestor) && ancestor != "/")
        ancestor = QFileInfo(ancestor).absolutePath();
    QStringList candidates{ancestor, QFileInfo(ancestor).absolutePath(), m_directory,
                           m_directory + "/theme", m_directory + "/theme/colors.toml", m_directory + "/colors.toml"};
    candidates.removeDuplicates();
    for (const auto &path : candidates)
        if (QFileInfo::exists(path))
            m_watcher.addPath(path);

    // Omarchy's current-theme folder keeps colors.toml in theme/; a theme's
    // own folder (CYMTX_THEME_DIR, for checking a theme without switching
    // to it) keeps it at the top.
    const QString colours = QFileInfo::exists(m_directory + "/theme/colors.toml") || !QFileInfo::exists(m_directory + "/colors.toml")
                                ? m_directory + "/theme/colors.toml" : m_directory + "/colors.toml";
    const auto accent = readAccent(colours);
    const auto palette = readPalette(colours, accent);
    const QString text = readTheme(colours);
    const QString background = firstColour(text, {"background", "bg"}, "#0a0a0d");
    const QString foreground = firstColour(text, {"foreground", "fg"}, "#f4f4f7");
    const QString mode = modeOf(text, background);
    QFile nameFile(m_directory + "/theme.name");
    const QString name = nameFile.open(QIODevice::ReadOnly) ? QString::fromUtf8(nameFile.read(256)).trimmed()
                                                            : QFileInfo(m_directory).fileName();
    if (accent != m_accent || palette != m_palette || background != m_background || foreground != m_foreground
        || mode != m_mode || name != m_name) {
        m_accent = accent;
        m_palette = palette;
        m_background = background;
        m_foreground = foreground;
        m_mode = mode;
        m_name = name;
        emit changed();
    }
}
