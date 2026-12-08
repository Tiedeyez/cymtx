#pragma once

#include <QJsonObject>
#include <QObject>
#include <QTcpServer>

class AudioOutput;
class Player;
class QTcpSocket;

// CymtX on your phone: a small page with what is playing, play/pause,
// skip, seek, volume and the queue. It is served on 127.0.0.1 only, and
// reaches the phone over your tailnet (tailscale serve, never Funnel) only
// when you share it.
//
// Two locks, like omacode's: a long random token in the address, checked on
// every request, and on the tailnet, the Tailscale-User-Login header that
// tailscale serve adds must be you (a local program could set that header
// itself, which is why the token is always needed too).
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
    QString token() const { return m_token; }

    // The token from a request path ("/<token>/x" or "/cymtx/<token>/x");
    // `rest` gets what follows it. Exposed for tests.
    static QString splitPath(const QString &path, QString &rest);
    // Lets the page play CymtX on the phone itself (AudioOutput's phone
    // output, streamed at <token>/listen.mp3).
    void setAudio(AudioOutput *audio);
    int listeners() const { return int(m_listeners.size()); }
    // Whose tailnet login may use it (for tests: set it directly).
    void setOwner(const QString &login) { m_owner = login; }

public slots:
    // tailscale serve --bg --set-path /cymtx http://127.0.0.1:<port>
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
    void serve(QTcpSocket *socket);
    void answer(QTcpSocket *socket, int status, const QByteArray &type, const QByteArray &body);
    QJsonObject handle(const QString &method, const QString &rest, const QByteArray &body, int &status);
    void readTailscale();
    void listen(QTcpSocket *socket);
    void send(const QByteArray &mp3);
    void save();
    void load();

    Player *m_player;
    AudioOutput *m_audio = nullptr;
    QList<QTcpSocket *> m_listeners;
    QString m_file;
    QTcpServer m_server;
    bool m_enabled = false, m_shared = false;
    QString m_token, m_owner, m_host, m_error;
    quint16 m_savedPort = 0;
};
