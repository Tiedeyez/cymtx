#include "listens.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QSaveFile>
#include <QSet>
#include <QStandardPaths>

#include "library.h"
#include "player.h"

namespace {
QString kindOf(const QString &path) {
    if (path.startsWith("radio:"))
        return QStringLiteral("radio");
    if (path.startsWith("pod:"))
        return QStringLiteral("podcast");
    if (path.startsWith("sub:") || path.startsWith("jf:") || path.startsWith("plex:"))
        return QStringLiteral("server");
    return QStringLiteral("song");
}
QString cut(const QString &s, int n = 300) { return s.left(n); }
} // namespace

ListenLog::ListenLog(const QString &stateDirectory, QObject *parent) : QObject(parent) {
    const QString state = stateDirectory.isEmpty()
                              ? QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation) + "/cymtx"
                              : stateDirectory;
    m_dir = state + "/listens";
    m_settings = m_dir + "/settings.json";
    QFile in(m_settings);
    if (in.open(QIODevice::ReadOnly) && in.size() < 4096)
        m_paused = QJsonDocument::fromJson(in.readAll()).object().value("paused").toBool();
}

void ListenLog::follow(Player *player, std::function<void(Listen &)> describe) {
    connect(player, &Player::listened, this,
            [this, describe](const QString &path, const Track &t, double seconds, bool counted, double bpm) {
                Listen l;
                l.seconds = int(seconds);
                l.start = QDateTime::currentSecsSinceEpoch() - l.seconds;
                l.path = path;
                l.kind = kindOf(path);
                l.title = t.title;
                l.artist = t.artist;
                l.album = t.album;
                l.genre = t.genre;
                l.cover = t.albumId;
                l.bpm = bpm > 0 ? int(bpm + 0.5) : 0;
                l.counted = counted;
                if (describe)
                    describe(l);
                record(l);
            });
    // What is playing when CymtX closes counts too.
    connect(QCoreApplication::instance(), &QCoreApplication::aboutToQuit, player, &Player::finishListen);
}

QJsonObject ListenLog::toJson(const Listen &l) {
    QJsonObject o{{"t", l.start}, {"s", l.seconds}, {"p", l.path}, {"k", l.kind}, {"ti", l.title}};
    auto put = [&o](const char *k, const QString &v) {
        if (!v.isEmpty())
            o.insert(QLatin1String(k), v);
    };
    put("ar", l.artist);
    put("al", l.album);
    put("g", l.genre);
    put("c", l.country);
    put("cv", l.cover);
    if (l.bpm > 0)
        o.insert("b", l.bpm);
    if (l.counted)
        o.insert("n", true);
    return o;
}

Listen ListenLog::fromJson(const QJsonObject &o) {
    Listen l;
    l.start = qint64(o.value("t").toDouble());
    l.seconds = std::clamp(o.value("s").toInt(), 0, 24 * 3600);
    l.path = cut(o.value("p").toString(), 4096);
    l.kind = cut(o.value("k").toString(), 16);
    l.title = cut(o.value("ti").toString());
    l.artist = cut(o.value("ar").toString());
    l.album = cut(o.value("al").toString());
    l.genre = cut(o.value("g").toString(), 80);
    l.country = cut(o.value("c").toString(), 80);
    l.cover = cut(o.value("cv").toString(), 64);
    l.bpm = std::clamp(o.value("b").toInt(), 0, 400);
    l.counted = o.value("n").toBool();
    return l;
}

QString ListenLog::fileFor(const QDate &month) const {
    return m_dir + "/" + month.toString("yyyy-MM") + ".jsonl";
}

void ListenLog::record(const Listen &listen) {
    if (m_paused || listen.seconds < MinimumSeconds || listen.path.isEmpty())
        return;
    QDir().mkpath(m_dir);
    QFile::setPermissions(m_dir, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    const QDate month = QDateTime::fromSecsSinceEpoch(listen.start).date();
    QFile out(fileFor(QDate(month.year(), month.month(), 1)));
    const bool fresh = !out.exists();
    if (!out.open(QIODevice::Append | QIODevice::WriteOnly))
        return;
    if (fresh)
        out.setPermissions(QFile::ReadOwner | QFile::WriteOwner);
    out.write(QJsonDocument(toJson(listen)).toJson(QJsonDocument::Compact) + '\n');
    out.close();
    emit recorded();
}

std::vector<Listen> ListenLog::read(const QDate &from, const QDate &to) const {
    std::vector<Listen> out;
    if (!from.isValid() || !to.isValid() || from >= to)
        return out;
    const qint64 start = from.startOfDay().toSecsSinceEpoch(), end = to.startOfDay().toSecsSinceEpoch();
    for (QDate m(from.year(), from.month(), 1); m < to; m = m.addMonths(1)) {
        QFile in(fileFor(m));
        if (!in.open(QIODevice::ReadOnly) || in.size() > MaxMonthFile)
            continue;
        while (!in.atEnd()) {
            const QByteArray line = in.readLine(64 * 1024).trimmed();
            if (line.isEmpty())
                continue;
            const Listen l = fromJson(QJsonDocument::fromJson(line).object());
            if (l.start >= start && l.start < end && l.seconds > 0)
                out.push_back(l);
        }
    }
    std::stable_sort(out.begin(), out.end(), [](const Listen &a, const Listen &b) { return a.start < b.start; });
    return out;
}

QDate ListenLog::firstMonth() const {
    QDate first;
    for (const QString &name : QDir(m_dir).entryList({"????-??.jsonl"}, QDir::Files, QDir::Name)) {
        const QDate d = QDate::fromString(name.left(7) + "-01", "yyyy-MM-dd");
        if (d.isValid() && QFileInfo(m_dir + "/" + name).size() > 0)
            return d;
    }
    return first;
}

QStringList ListenLog::artistsBefore(const QDate &before) const {
    const QDate first = firstMonth();
    QSet<QString> seen;
    if (first.isValid())
        for (const Listen &l : read(first, before))
            if (!l.artist.isEmpty())
                seen.insert(l.artist.toLower());
    return QStringList(seen.begin(), seen.end());
}

void ListenLog::setPaused(bool paused) {
    if (paused == m_paused)
        return;
    m_paused = paused;
    saveSettings();
    emit pausedChanged();
}

void ListenLog::saveSettings() {
    QDir().mkpath(m_dir);
    QSaveFile out(m_settings);
    if (!out.open(QIODevice::WriteOnly))
        return;
    out.write(QJsonDocument(QJsonObject{{"paused", m_paused}}).toJson(QJsonDocument::Compact));
    out.commit();
}

int ListenLog::forget(const QDate &from, const QDate &to) {
    int gone = 0;
    for (const QString &name : QDir(m_dir).entryList({"????-??.jsonl"}, QDir::Files)) {
        const QDate d = QDate::fromString(name.left(7) + "-01", "yyyy-MM-dd");
        if (d.isValid() && d >= QDate(from.year(), from.month(), 1) && d < to && QFile::remove(m_dir + "/" + name))
            ++gone;
    }
    emit recorded();
    return gone;
}
