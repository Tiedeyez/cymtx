#pragma once

#include <QJsonObject>
#include <QObject>
#include <QHash>
#include <QElapsedTimer>
#include <QPointer>
#include <QTcpServer>
#include <QTimer>
#include <vector>
#include <QUrlQuery>
#include <QVariantMap>

class AudioOutput;
class Player;
class Playlists;
class Podcasts;
class Radio;
class Recap;
class Spectrum;
class Theme;
class QTcpSocket;

// CymtX on your phone: a web app (it can go on the Home Screen) with the
// library, playlists, radio, podcasts, the queue and the sound settings,
// and it can be the speaker too (setAudio). Titles go out, file paths never:
// songs are named by a short hash of their path. It is served on 127.0.0.1 only, and
// reaches the phone over your tailnet (tailscale serve, never Funnel) only
// when you share it.
//
// Two locks, like omacode's: a long random token in the address, checked on
// every request, and on the tailnet, the Tailscale-User-Login header that
// tailscale serve adds must be you (a local program could set that header
// itself, which is why the token is always needed too). Shared, tailscale
// serve gets a listener of its own, which refuses a request without that
// header: a tagged device, or anything else that leaves it out, is never you.
class PhoneRemote : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool enabled READ enabled WRITE setEnabled NOTIFY changed)
    Q_PROPERTY(bool shared READ shared NOTIFY changed)
    Q_PROPERTY(QString link READ link NOTIFY changed)       // on this computer
    Q_PROPERTY(QString phoneLink READ phoneLink NOTIFY changed)  // over the tailnet
    Q_PROPERTY(QString error READ error NOTIFY changed)

public:
    PhoneRemote(Player *player, const QString &configDirectory = {}, QObject *parent = nullptr);
    ~PhoneRemote() override;

    bool enabled() const { return m_enabled; }
    void setEnabled(bool on);
    bool shared() const { return m_shared; }
    QString link() const;
    QString phoneLink() const { return m_shared && !m_host.isEmpty() ? "https://" + m_host + "/cymtx/" + m_token + "/" : QString(); }
    QString error() const { return m_error; }
    quint16 port() const { return m_server.serverPort(); }
    // The listener tailscale serve sends the tailnet to (0 when not shared).
    quint16 tailnetPort() const { return m_tailnet.serverPort(); }
    QString token() const { return m_token; }

    // The token from a request path ("/<token>/x" or "/cymtx/<token>/x");
    // `rest` gets what follows it. Exposed for tests.
    static QString splitPath(const QString &path, QString &rest);
    // Lets the page play CymtX on the phone itself (AudioOutput's phone
    // output, streamed at <token>/listen.mp3).
    void setAudio(AudioOutput *audio);
    int listeners() const { return int(m_listeners.size()); }
    // What the app browses besides the queue; any may be left out.
    void setSources(Playlists *playlists, Radio *radio, Podcasts *podcasts, Theme *theme);
    void setRecap(Recap *recap) { m_recap = recap; }
    // The music's spectrum, streamed to the phone's visualiser (api/visual).
    void setSpectrum(Spectrum *spectrum);
    int watchers() const { return int(m_watchers.size()); }
    // An oscilloscope trace for the phone: from a rising zero crossing near
    // the middle of `wave`, about 15 ms of sound averaged into 128 columns,
    // each a byte (128 is silence). The same trigger as the desktop's Phosphor.
    static QByteArray scopeTrace(const std::vector<float> &wave);
    // A song's id on the phone: 16 characters of a hash of its path.
    static QString trackId(const QString &path);
    // Whose tailnet login may use it (for tests: set it directly).
    void setOwner(const QString &login) { m_owner = login; }
    // The tailscale program to run instead of the system one; empty runs
    // none. For tests, so they never depend on this machine's tailnet.
    void setTailscaleTool(const QString &path) {
        m_tailscaleTool = path;
        m_tailscaleSet = true;
    }

public slots:
    // tailscale serve --bg --set-path /cymtx http://127.0.0.1:<tailnetPort>
    void share();
    // Off the tailnet again.
    void unshare();
    // A new token: every old link stops working.
    void rotate();

public:
    QJsonObject command(const QStringList &args);

signals:
    void changed();

private:
    void serve(QTcpSocket *socket, bool tailnet);
    bool openTailnet();
    void answer(QTcpSocket *socket, int status, const QByteArray &type, const QByteArray &body);
    QJsonObject handle(const QString &method, const QString &rest, const QUrlQuery &query, const QByteArray &body,
                       int &status);
    void cover(QTcpSocket *socket, const QString &id, int size);
    QJsonObject trackJson(const QString &path) const;
    QStringList pathsFor(const QJsonValue &ids);
    QVariantMap station(const QString &uuid) const;
    void readTailscale();
    QString tailscaleTool() const;
    void listen(QTcpSocket *socket, const QString &nonce);
    void send(const QByteArray &mp3);
    void watch(QTcpSocket *socket, const QUrlQuery &query);
    void sendVisual();
    void save();
    void load();

    Player *m_player;
    Playlists *m_playlists = nullptr;
    Radio *m_radio = nullptr;
    Podcasts *m_podcasts = nullptr;
    Theme *m_theme = nullptr;
    Recap *m_recap = nullptr;
    QHash<QString, QString> m_ids;  // track id -> path, rebuilt when the library changes
    AudioOutput *m_audio = nullptr;
    QList<QTcpSocket *> m_listeners;
    // Per stream: the page's name for it, and the MP3 bytes sent so far,
    // which at a constant bit rate say exactly how far into it the phone is.
    QHash<QTcpSocket *, QString> m_nonces;
    QHash<QTcpSocket *, qint64> m_sent;
    struct Watcher {
        QTcpSocket *socket;
        QString nonce;
        bool wave;
        qint64 every, due;
    };
    QList<Watcher> m_watchers;
    QPointer<Spectrum> m_spectrum;
    QTimer m_keepAlive;
    QElapsedTimer m_clock;
    QString m_file;
    QTcpServer m_server;
    QTcpServer m_tailnet;  // only tailscale serve points here
    bool m_enabled = false, m_shared = false, m_tailscaleSet = false;
    QString m_token, m_owner, m_host, m_error, m_tailscaleTool;
    quint16 m_savedPort = 0, m_savedTailnetPort = 0;
};
