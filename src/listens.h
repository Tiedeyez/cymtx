#pragma once

#include <QDate>
#include <QJsonObject>
#include <QObject>
#include <QString>
#include <QStringList>
#include <functional>
#include <vector>

struct Track;
class Player;

// One stretch of listening: a song, a station or an episode.
struct Listen {
    qint64 start = 0;   // seconds since the epoch, when it began
    int seconds = 0;    // how long it played
    QString path;       // file, or radio:/pod:/sub:/jf:/plex: address
    QString kind;       // song, radio, podcast, server
    QString title, artist, album, genre, country, cover;
    int bpm = 0;
    bool counted = false;  // long enough to be a play (half, or four minutes)
};

// Your listening history, for Recap: one line per listen, in a file per
// month under ~/.local/state/cymtx/listens/ (YYYY-MM.jsonl, only you can
// read it). It never leaves the computer. It can be paused (nothing is
// written meanwhile) and forgotten, a month, a year or all of it.
class ListenLog : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool paused READ paused WRITE setPaused NOTIFY pausedChanged)

public:
    explicit ListenLog(const QString &stateDirectory = {}, QObject *parent = nullptr);

    // Listens shorter than this are not kept (a skip is not listening).
    static constexpr int MinimumSeconds = 10;
    // A month file larger than this is not read (a broken or hostile file).
    static constexpr qint64 MaxMonthFile = 64 << 20;

    // Follows a player: every listen it reports is written down. `describe`
    // fills in what the track alone can't (a station's country).
    void follow(Player *player, std::function<void(Listen &)> describe = {});

    void record(const Listen &listen);
    // Everything from `from` (inclusive) to `to` (exclusive), oldest first.
    std::vector<Listen> read(const QDate &from, const QDate &to) const;
    // The first month with any listening, or an invalid date.
    QDate firstMonth() const;
    // Every artist heard before `before`, lower-cased.
    QStringList artistsBefore(const QDate &before) const;

    bool paused() const { return m_paused; }
    void setPaused(bool paused);
    // Deletes the months from `from` to `to` (exclusive); returns how many
    // files went.
    int forget(const QDate &from, const QDate &to);
    QString directory() const { return m_dir; }

    static QJsonObject toJson(const Listen &l);
    static Listen fromJson(const QJsonObject &o);

signals:
    void pausedChanged();
    void recorded();

private:
    QString fileFor(const QDate &month) const;
    void saveSettings();

    QString m_dir, m_settings;
    bool m_paused = false;
};
