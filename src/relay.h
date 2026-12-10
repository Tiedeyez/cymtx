#pragma once

#include <QHash>
#include <QMutex>
#include <QObject>
#include <QString>
#include <QUrl>
#include <functional>
#include "net.h"

class QThread;
class RelayServer;

// What ffmpeg reads for anything that isn't a file. ffmpeg only ever talks to
// 127.0.0.1 (its protocol whitelist stays "http,tcp"), and CymtX fetches the
// real address itself with the limits in net.h. So a server's token or
// password is never on a command line where `ps` could show it, seeking
// still works (Range requests are passed through), and an internet radio
// station's song titles (ICY metadata) are read out of the stream on the way.
struct RelayTarget {
    QUrl url;
    Net::Headers headers;
    bool icy = false;  // ask for and strip ICY metadata (radio)
    QString key;       // the queue item the stream titles belong to
    int depth = 0;     // playlists followed to get here
    bool publicOnly = false;  // from a listing or feed: see Net::Request
};

class Relay : public QObject {
    Q_OBJECT
public:
    static Relay *instance();
    ~Relay() override;

    // A loopback URL for `target`, valid while CymtX runs. Thread-safe.
    QString publish(const RelayTarget &target);
    // The target a loopback path stands for; false for anything else.
    bool lookup(const QByteArray &path, RelayTarget &out);

    static constexpr int MaxTargets = 4096;
    static constexpr int MaxPlaylist = 1 << 20;
    static constexpr int MaxPlaylistDepth = 3;

    // Playlists on the way to the audio (exposed for tests).
    static bool isHls(const QByteArray &body);
    // Every URI line and URI="..." attribute replaced by publish(url);
    // a line whose address can't be relayed is dropped.
    static QByteArray rewriteHls(const QByteArray &body, const QUrl &base,
                                 const std::function<QString(const QUrl &)> &publish);
    // The first stream a .pls or plain .m3u names.
    static QUrl firstEntry(const QByteArray &body, const QUrl &base);
    // The target for an address a playlist names. The parent's headers
    // (a server's sign-in token) only go along when the address is on the
    // same scheme, host and port; a playlist can name any host.
    static RelayTarget childTarget(const RelayTarget &parent, const QUrl &url, bool icy);

    // Splits ICY metadata out of a stream: feed() returns the audio bytes
    // and collects any StreamTitle seen. Exposed for tests.
    class IcyFilter {
    public:
        explicit IcyFilter(int interval) : m_interval(interval), m_until(interval) {}
        QByteArray feed(const QByteArray &bytes);
        QStringList titles() { QStringList t; t.swap(m_titles); return t; }
        static QString parseTitle(const QByteArray &block);

    private:
        int m_interval;
        int m_until;
        int m_metaLeft = -1;  // -1: reading audio
        QByteArray m_meta;
        QStringList m_titles;
    };

signals:
    // Emitted on the GUI thread.
    void streamTitle(const QString &key, const QString &title);

private:
    Relay();
    QThread *m_thread = nullptr;
    RelayServer *m_server = nullptr;
    QString m_base;  // http://127.0.0.1:<port>/<secret>/
    QMutex m_lock;
    QHash<QString, RelayTarget> m_targets;
    QHash<QString, QString> m_bySignature, m_signatures;
    QStringList m_order;
    quint64 m_next = 0;
};
