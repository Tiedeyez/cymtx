#pragma once

#include <QElapsedTimer>
#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QTimer>
#include <QVariantList>
#include <memory>
#include "player.h"

class Capture;

// Follow another app: whatever Spotify, a browser (YouTube Music, Apple
// Music, Tidal or SoundCloud on the web), or any player that speaks MPRIS
// is playing, CymtX shows its song, cover and lyrics and draws it with its
// visuals, and the play, next and previous keys steer that app.
//
// The other app keeps doing the playing; CymtX never re-plays or changes
// its sound. It listens to that app's own PipeWire stream (src/capture.h)
// only to draw it, or, if you choose, to everything an output plays.
class Follow : public QObject, public ExternalPlayback {
    Q_OBJECT
    Q_PROPERTY(QVariantList players READ players NOTIFY playersChanged)
    Q_PROPERTY(bool active READ active NOTIFY changed)
    Q_PROPERTY(QString service READ service NOTIFY changed)
    Q_PROPERTY(QString identity READ identity NOTIFY changed)
    Q_PROPERTY(bool everything READ everything NOTIFY changed)
    // Sound is arriving from the app (it may be paused, or not found yet).
    Q_PROPERTY(bool hearing READ hearing NOTIFY hearingChanged)

public:
    explicit Follow(Player *player, QObject *parent = nullptr);
    ~Follow() override;

    QVariantList players() const { return m_players; }
    bool active() const { return !m_service.isEmpty() || m_everything; }
    QString service() const { return m_service; }
    QString identity() const { return m_identity; }
    bool everything() const { return m_everything; }
    bool hearing() const { return m_hearing; }

    // A stream from pw-dump, for matching an app to its sound.
    struct StreamNode {
        QString serial, binary, name;
        qint64 pid = 0;
        bool running = false;
    };
    static QList<StreamNode> parseStreams(const QByteArray &pwDump);
    // The stream that belongs to the process `pid` (or one of its children,
    // as a browser's audio process is), else one named like the app.
    static QString pickStream(const QList<StreamNode> &streams, qint64 pid, const QString &binary,
                              const QString &identity, const std::function<qint64(qint64)> &parentOf);

    // ExternalPlayback
    QString externalKey() const override { return QStringLiteral("follow:") + (m_identity.isEmpty() ? m_service : m_identity); }
    QString externalTitle() const override;
    QString externalArtist() const override { return m_artist; }
    QString externalAlbum() const override { return m_album; }
    QString externalCover() const override { return m_cover; }
    double externalPosition() const override;
    double externalDuration() const override { return m_length; }
    bool externalPlaying() const override { return m_playing; }
    void externalToggle() override { call("PlayPause"); }
    void externalNext() override { call("Next"); }
    void externalPrevious() override { call("Previous"); }
    void externalSeek(double seconds) override;

public slots:
    void refresh();
    // A player's MPRIS name (from `players`); `everything` draws all that
    // plays instead of only that app.
    void start(const QString &service, bool everything = false);
    void stop();

public:
    QJsonObject command(const QStringList &args);

signals:
    void playersChanged();
    void changed();
    void hearingChanged();

private:
    void poll();
    void read(const QVariantMap &props);
    void ensureCapture();
    void startCapture(const QString &target, bool monitor);
    void call(const QString &method, const QVariantList &args = {});

    Player *m_player;
    QVariantList m_players;
    QHash<QString, QString> m_identities;
    QString m_service, m_identity, m_binary;
    qint64 m_pid = 0;
    bool m_everything = false;
    QString m_title, m_artist, m_album, m_cover, m_trackId;
    double m_length = 0, m_position = 0;
    bool m_playing = false;
    QElapsedTimer m_since;  // since m_position was read
    std::unique_ptr<Capture> m_capture;
    bool m_hearing = false;
    bool m_finding = false;
    QTimer m_poll, m_listPoll;
    int m_missing = 0;
};
