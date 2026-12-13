#pragma once

#include <QElapsedTimer>
#include <QFileSystemWatcher>
#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QProcess>
#include <QTimer>

class Theme : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString accent READ accent NOTIFY changed)
    Q_PROPERTY(int radius READ radius NOTIFY changed)
    // The theme's own colours for visuals that want more than the accent:
    // accent, cyan, blue, magenta, bright cyan, foreground (always six).
    Q_PROPERTY(QStringList palette READ palette NOTIFY changed)

public:
    explicit Theme(const QString &currentDirectory = {}, QObject *parent = nullptr, const QString &hyprctl = {});
    ~Theme() override;

    QString accent() const { return m_accent; }
    int radius() const { return m_radius; }
    QStringList palette() const { return m_palette; }

    // The theme as the phone draws it: name, mode ("dark"/"light"),
    // background, foreground, accent.
    QJsonObject look() const;

    // Every theme "omarchy theme list" offers, with the colours a picker
    // shows (id, name, background, foreground, accent, current). The user's
    // folder wins over Omarchy's on the same id; a theme made for other
    // hardware is left out, as is any id that isn't a plain folder name.
    QJsonArray installed() const;
    static QJsonArray listThemes(const QStringList &roots, const QString &current);
    // Switches the whole desktop with omarchy-theme-set, for an id from
    // installed() only. False for anything else, or within 3 s of the last.
    bool apply(const QString &id);
    // Test seams: where themes live and which program switches them.
    void setThemeRoots(const QStringList &roots) { m_roots = roots; }
    void setThemeTool(const QString &tool) { m_tool = tool; }

    static QString readAccent(const QString &path);
    // Six colours from colors.toml; missing ones fall back to the accent.
    static QStringList readPalette(const QString &path, const QString &accent);

signals:
    void changed();

private:
    void reload();
    void refreshRounding();

    QString m_directory;
    QString m_accent = "#FFD60A";
    QStringList m_palette;
    QString m_name, m_mode = "dark", m_background = "#0a0a0d", m_foreground = "#f4f4f7";
    QStringList m_roots;
    QString m_tool;
    QElapsedTimer m_lastApply;
    QFileSystemWatcher m_watcher;
    QTimer m_debounce;
    QString m_hyprctl;
    int m_radius = 0;
    QProcess m_roundingProcess;
    QTimer m_roundingPoll, m_roundingTimeout;
};
