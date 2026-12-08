#pragma once

#include <QElapsedTimer>
#include <QJsonObject>
#include <QObject>
#include <QProcess>
#include <QTcpServer>
#include <QTimer>
#include <QVariantList>
#include <functional>
#include <memory>
#include "player.h"

class Capture;
class WebSocket;

// Spotify, through Spotify's own player for Linux: Soloist, a headless
// Spotify Connect device that needs Spotify Premium. CymtX browses your
// playlists, saved albums, liked songs and search with the Spotify Web API
// (your own client ID), tells Soloist what to play over its local socket,
// and shows and draws it like any other music.
//
// Spotify's rules: its music may not be mixed, overlapped or altered, so
// Soloist plays straight to your speakers. Blend, Drift, the equalizer,
// loudness levelling and headphone correction never touch it. CymtX listens
// to Soloist's sound only to draw the visuals.
//
// What it needs from you (Spotify's terms make each person bring their
// own): a Soloist API key and a Web API client ID from Spotify for
// Developers, kept in ~/.config/cymtx/spotify.json (only you can read it).
// Soloist itself is downloaded from Spotify when you ask, never shipped.
class Spotify : public QObject, public ExternalPlayback {
    Q_OBJECT
    Q_PROPERTY(bool ready READ ready NOTIFY stateChanged)          // keys entered
    Q_PROPERTY(bool installed READ installed NOTIFY stateChanged)  // Soloist is here
    Q_PROPERTY(bool signedIn READ signedIn NOTIFY stateChanged)    // Web API token
    Q_PROPERTY(bool connected READ connected NOTIFY stateChanged)  // Soloist running and logged in
    Q_PROPERTY(bool busy READ busy NOTIFY stateChanged)
    Q_PROPERTY(QString error READ error NOTIFY stateChanged)
    Q_PROPERTY(QString note READ note NOTIFY stateChanged)         // what Soloist last said
    Q_PROPERTY(QString clientId READ clientId NOTIFY stateChanged)
    Q_PROPERTY(QVariantList playlists READ playlists NOTIFY listsChanged)
    Q_PROPERTY(QVariantList tracks READ tracks NOTIFY tracksChanged)
    Q_PROPERTY(QString tracksTitle READ tracksTitle NOTIFY tracksChanged)
    Q_PROPERTY(QVariantList albums READ albums NOTIFY listsChanged)

public:
    explicit Spotify(Player *player, const QString &configDirectory = {}, const QString &dataDirectory = {},
                     QObject *parent = nullptr);
    ~Spotify() override;

    bool ready() const { return !m_clientId.isEmpty() && !m_soloistKey.isEmpty(); }
    bool installed() const;
    bool signedIn() const { return !m_refresh.isEmpty(); }
    bool connected() const { return m_loggedIn; }
    bool busy() const { return m_busy > 0; }
    QString error() const { return m_error; }
    QString note() const { return m_note; }
    QString clientId() const { return m_clientId; }
    QVariantList playlists() const { return m_playlists; }
    QVariantList tracks() const { return m_tracks; }
    QString tracksTitle() const { return m_tracksTitle; }
    QVariantList albums() const { return m_albums; }

    static constexpr quint16 CallbackPort = 47853;
    static QString redirectUri() { return QStringLiteral("http://127.0.0.1:%1/callback").arg(CallbackPort); }
    static QString downloadUrl();  // Spotify's own CDN, for this machine
    // PKCE (RFC 7636): base64url(sha256(verifier)), no padding.
    static QString challenge(const QString &verifier);
    // A track from the Web API as CymtX lists it ({uri,title,artist,
    // album,duration,art}); empty for anything that isn't a playable track.
    static QVariantMap parseTrack(const QJsonObject &o);
    // Where Soloist says its control socket is (files in its data folder).
    static bool readEndpoint(const QString &dataDir, QString &host, quint16 &port);

    // ExternalPlayback
    QString externalKey() const override;
    QString externalTitle() const override;
    QString externalArtist() const override;
    QString externalAlbum() const override;
    QString externalCover() const override { return m_cover; }
    double externalPosition() const override;
    double externalDuration() const override;
    bool externalPlaying() const override { return m_status == "playing"; }
    void externalToggle() override;
    void externalNext() override { playIndex(m_index + 1); }
    void externalPrevious() override;
    void externalSeek(double seconds) override;

public slots:
    void setup(const QString &clientId, const QString &soloistKey);
    void forget();
    void install();
    void pair();
    void signIn();
    void connectPlayer();
    void loadLibrary();
    void openPlaylist(const QString &id, const QString &name);
    void openAlbum(const QString &id, const QString &name);
    void likedSongs();
    void search(const QString &text);
    void closeList();
    void play(const QVariantList &tracks, int index);
    void release();  // CymtX's own music takes over

public:
    QJsonObject command(const QStringList &args);

signals:
    void stateChanged();
    void listsChanged();
    void tracksChanged();
    void openLink(const QString &url);

private:
    using Done = std::function<void(const QJsonObject &, const QString &)>;
    void api(const QString &path, const QList<QPair<QString, QString>> &query, Done done);
    void withToken(std::function<void(const QString &)> then);
    void token(const QList<QPair<QString, QString>> &form, std::function<void(const QString &)> then);
    void collectTracks(const QString &path, const QString &title, const QString &key);
    void startDaemon();
    void onEvent(const QJsonObject &e);
    void send(const QJsonObject &command);
    void playIndex(int index);
    void ensureCapture();
    void setBusy(int delta);
    void fail(const QString &text);
    void say(const QString &text);
    void save();
    void load();
    QString binary() const;

    Player *m_player;
    QString m_file, m_dir;
    QString m_clientId, m_soloistKey, m_refresh, m_access;
    qint64 m_expires = 0;
    QString m_verifier, m_state;
    QTcpServer m_callback;
    QTimer m_callbackTimeout;
    std::unique_ptr<QProcess> m_daemon;
    std::unique_ptr<WebSocket> m_socket;
    QTimer m_endpointPoll, m_capturePoll;
    int m_endpointTries = 0;
    bool m_loggedIn = false;
    int m_busy = 0;
    QString m_error, m_note;
    QVariantList m_playlists, m_albums, m_tracks;
    QString m_tracksTitle;
    // Playing
    QVariantList m_queue;
    int m_index = -1;
    QString m_status, m_itemUri, m_cover;
    double m_positionMs = 0, m_speed = 0, m_durationMs = 0;
    QElapsedTimer m_since;
    bool m_started = false, m_userPaused = false;
    std::unique_ptr<Capture> m_capture;
    bool m_finding = false;
};
