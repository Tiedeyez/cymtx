#pragma once

#include <QHash>
#include <QJsonDocument>
#include <QJsonObject>
#include <QObject>
#include <QTimer>
#include <QVariantList>
#include <functional>
#include "net.h"

class Player;
class Sources;

// Your own music on your own server: Navidrome and every other server that
// speaks the (Open)Subsonic API, Jellyfin, and Plex. Browse its albums,
// search it, and play: songs come through the relay as the original files,
// so Blend, the EQ, loudness and the visuals all work as with local music.
//
// Credentials stay on this computer in ~/.config/cymtx/servers.json (only
// you can read it): a Subsonic password (the protocol needs it to sign each
// request; it is never sent as is), or a Jellyfin or Plex token (passwords
// for those are sent once to get the token and never kept). They are never
// in a log, the state files, status output, or a cover's saved address.
class Servers : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList list READ list NOTIFY listChanged)
    Q_PROPERTY(QString current READ current WRITE setCurrent NOTIFY currentChanged)
    Q_PROPERTY(QVariantList albums READ albums NOTIFY albumsChanged)
    Q_PROPERTY(QVariantList songs READ songs NOTIFY songsChanged)
    Q_PROPERTY(QVariantMap album READ album NOTIFY songsChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(QString error READ error NOTIFY busyChanged)
    Q_PROPERTY(QString plexLink READ plexLink NOTIFY plexChanged)

public:
    struct Server {
        QString id, kind, name, url, user;
        QString secret;  // Subsonic password or OpenSubsonic API key; Jellyfin/Plex token
        QString userId;  // Jellyfin
    };

    Servers(Sources *sources, Player *player, const QString &configDirectory = {}, QObject *parent = nullptr);
    ~Servers() override;

    QVariantList list() const;
    QString current() const { return m_current; }
    void setCurrent(const QString &id);
    QVariantList albums() const { return m_albums; }
    QVariantList songs() const { return m_songs; }
    QVariantMap album() const { return m_album; }
    bool busy() const { return m_busy > 0; }
    QString error() const { return m_error; }
    QString plexLink() const { return m_plexLink; }

    static const QStringList &kinds();  // "subsonic", "jellyfin", "plex"
    // A user-typed address, cleaned: scheme added, trailing slash dropped.
    static QUrl normalise(const QString &address, const QString &kind);
    // Subsonic's per-request signature: t = md5(password + salt).
    static QString subsonicToken(const QString &password, const QString &salt);
    bool find(const QString &id, Server &out) const;

    static constexpr int PageSize = 60;
    static constexpr int MaxServers = 12;

public slots:
    // Checks the login, and keeps the server only if it works.
    void add(const QString &kind, const QString &address, const QString &user, const QString &password);
    // Plex: opens plex.tv's sign-in in the browser (plexLink), then waits
    // for it and adds the server at `address`.
    void addPlex(const QString &address);
    void cancelPlex();
    void remove(const QString &id);
    void loadAlbums(const QString &sort = QStringLiteral("newest"), int offset = 0);
    void openAlbum(const QString &albumId);
    void search(const QString &text);
    void playAlbum(const QString &albumId, bool shuffle = false);
    void playSongs(const QVariantList &songs, int start = 0);
    void enqueueSongs(const QVariantList &songs);

public:
    // `cymtx server ...`.
    QJsonObject command(const QStringList &args, const QString &stdinPassword = {});

signals:
    void listChanged();
    void currentChanged();
    void albumsChanged();
    void songsChanged();
    void busyChanged();
    void plexChanged();
    void added(const QString &id);
    void message(const QString &text);

private:
    using Done = std::function<void(const QJsonDocument &doc, const QString &error)>;
    void call(const Server &s, const QString &path, const QList<QPair<QString, QString>> &query, Done done,
              const QByteArray &method = "GET", const QByteArray &body = {});
    Net::Headers headers(const Server &s) const;
    QUrl subsonicUrl(const Server &s, const QString &endpoint, QList<QPair<QString, QString>> query) const;
    QVariantMap albumMap(const Server &s, const QJsonObject &o);
    QVariantMap songMap(const Server &s, const QJsonObject &o);
    QString coverUrl(const Server &s, const QString &id) const;
    void openAlbumThen(const QString &albumId, std::function<void(const QVariantList &)> then);
    void setBusy(int delta);
    void fail(const QString &text);
    void save();
    void load();
    QString clientId();

    Sources *m_sources;
    Player *m_player;
    QString m_file;
    QList<Server> m_servers;
    QString m_current;
    QString m_clientId;
    QVariantList m_albums, m_songs;
    QVariantMap m_album;
    QHash<QString, QString> m_plexParts;  // plex:<server>:<key> -> part path
    int m_busy = 0;
    int m_generation = 0;
    QString m_error;
    // Plex PIN sign-in
    QString m_plexLink, m_plexAddress;
    qint64 m_plexPin = 0;
    QTimer m_plexPoll;
    int m_plexPolls = 0;
};
