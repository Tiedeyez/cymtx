#include "relay.h"

#include <QCoreApplication>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPointer>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QTcpServer>
#include <QTcpSocket>
#include <QThread>
#include <QTimer>
#include <memory>

namespace {
constexpr int MaxRequestHeader = 8192;
constexpr qint64 SocketHighWater = 512 * 1024;
constexpr qint64 ReplyBuffer = 256 * 1024;
constexpr int MaxTitle = 300;
} // namespace

// ---- ICY metadata ---------------------------------------------------------

QString Relay::IcyFilter::parseTitle(const QByteArray &block) {
    // StreamTitle='Artist - Title';StreamUrl='...';  A title can hold a
    // quote, so it ends at the first "';" rather than the first quote.
    const QByteArray key = "StreamTitle='";
    const int start = block.indexOf(key);
    if (start < 0)
        return {};
    const int from = start + int(key.size());
    int end = block.indexOf("';", from);
    if (end < 0)
        end = block.lastIndexOf('\'');
    if (end < from)
        return {};
    const QByteArray raw = block.mid(from, end - from);
    QString title = QString::fromUtf8(raw);
    if (title.contains(QChar::ReplacementCharacter))
        title = QString::fromLatin1(raw);
    title = title.simplified();
    title.remove(QRegularExpression(QStringLiteral("[\\x00-\\x1f\\x7f]")));
    return title.left(MaxTitle);
}

QByteArray Relay::IcyFilter::feed(const QByteArray &bytes) {
    if (m_interval <= 0)
        return bytes;
    QByteArray audio;
    audio.reserve(bytes.size());
    int i = 0;
    const int n = int(bytes.size());
    while (i < n) {
        if (m_metaLeft == -1) {
            const int take = std::min(m_until, n - i);
            audio.append(bytes.constData() + i, take);
            i += take;
            m_until -= take;
            if (m_until == 0)
                m_metaLeft = -2;  // the next byte is the length
        } else if (m_metaLeft == -2) {
            m_metaLeft = uchar(bytes[i++]) * 16;
            m_meta.clear();
            if (m_metaLeft == 0) {
                m_metaLeft = -1;
                m_until = m_interval;
            }
        } else {
            const int take = std::min(m_metaLeft, n - i);
            m_meta.append(bytes.constData() + i, take);
            i += take;
            m_metaLeft -= take;
            if (m_metaLeft == 0) {
                const QString title = parseTitle(m_meta);
                if (!title.isEmpty())
                    m_titles << title;
                m_metaLeft = -1;
                m_until = m_interval;
            }
        }
    }
    return audio;
}

// ---- server ---------------------------------------------------------------

// Everything one request to the relay needs while it streams.
struct RelaySession {
    QNetworkReply *reply = nullptr;
    QUrl url;  // where the answer came from (a pinned request's reply names the address, not the host)
    QPointer<QTcpSocket> client;
    RelayTarget target;
    std::unique_ptr<Relay::IcyFilter> filter;
    bool answered = false;
    bool playlist = false;
    QByteArray collected;
};


class RelayServer : public QObject {
public:
    explicit RelayServer(Relay *relay) : m_relay(relay) {}
    quint16 listen() {
        m_server = new QTcpServer(this);
        m_network = new QNetworkAccessManager(this);
        m_network->setAutoDeleteReplies(false);
        connect(m_server, &QTcpServer::newConnection, this, [this] {
            while (QTcpSocket *socket = m_server->nextPendingConnection())
                serve(socket);
        });
        return m_server->listen(QHostAddress::LocalHost, 0) ? m_server->serverPort() : 0;
    }

    static void finishPlaylist(Relay *relay, RelaySession &session);

private:
    void serve(QTcpSocket *socket);
    Relay *m_relay;
    QTcpServer *m_server = nullptr;
    QNetworkAccessManager *m_network = nullptr;
};

namespace {
QByteArray reason(int status) {
    switch (status) {
    case 200: return "OK";
    case 206: return "Partial Content";
    case 400: return "Bad Request";
    case 404: return "Not Found";
    case 405: return "Method Not Allowed";
    case 416: return "Range Not Satisfiable";
    default: return "Bad Gateway";
    }
}

void refuse(QTcpSocket *socket, int status) {
    socket->write("HTTP/1.1 " + QByteArray::number(status) + ' ' + reason(status) +
                  "\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
    socket->disconnectFromHost();
}
} // namespace

namespace {
bool looksLikePlaylist(const QByteArray &contentType, const QUrl &url) {
    const QByteArray type = contentType.toLower();
    const QString path = url.path().toLower();
    return type.contains("mpegurl") || type.contains("scpls") || path.endsWith(".m3u8") || path.endsWith(".m3u") ||
           path.endsWith(".pls");
}
} // namespace

void RelayServer::serve(QTcpSocket *socket) {
    connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
    auto *header = new QByteArray;
    auto *deadline = new QTimer(socket);
    deadline->setSingleShot(true);
    connect(deadline, &QTimer::timeout, socket, [socket] { socket->abort(); });
    deadline->start(5000);
    connect(socket, &QObject::destroyed, socket, [header] { delete header; });

    connect(socket, &QTcpSocket::readyRead, this, [this, socket, header, deadline] {
        if (socket->property("cymtxStarted").toBool()) {
            socket->readAll();  // nothing more is expected from ffmpeg
            return;
        }
        header->append(socket->readAll());
        if (header->size() > MaxRequestHeader)
            return refuse(socket, 400);
        const int end = header->indexOf("\r\n\r\n");
        if (end < 0)
            return;
        deadline->stop();
        socket->setProperty("cymtxStarted", true);
        const QList<QByteArray> lines = header->left(end).split('\n');
        const QList<QByteArray> request = lines.value(0).trimmed().split(' ');
        if (request.size() < 2 || request[0] != "GET")
            return refuse(socket, 405);
        auto session = std::make_shared<RelaySession>();
        if (!m_relay->lookup(request[1], session->target))
            return refuse(socket, 404);
        QByteArray range;
        for (const QByteArray &line : lines.mid(1)) {
            const int colon = line.indexOf(':');
            if (colon > 0 && line.left(colon).trimmed().toLower() == "range")
                range = line.mid(colon + 1).trimmed();
        }
        const RelayTarget &target = session->target;
        // A playlist's entries keep the flag, so they are checked here too.
        if (target.publicOnly && !Net::publicHost(target.url))
            return refuse(socket, 502);
        Net::Headers headers = target.headers;
        if (!range.isEmpty() && !target.icy)
            headers.append(qMakePair(QByteArray("Range"), range));
        if (target.icy)
            headers.append(qMakePair(QByteArray("Icy-MetaData"), QByteArray("1")));
        session->client = socket;
        Relay *relay = m_relay;

        auto answer = [session] {
            QNetworkReply *reply = session->reply;
            if (session->answered || !session->client)
                return;
            const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            // Qt reports each redirect on the way (podcast trackers chain
            // two or three); only the last answer counts.
            if (status >= 300 && status < 400 && !reply->isFinished())
                return;
            session->answered = true;
            if (status < 200 || status >= 300) {
                refuse(session->client, status == 416 ? 416 : status == 404 ? 404 : 502);
                reply->abort();
                return;
            }
            const QByteArray type = reply->header(QNetworkRequest::ContentTypeHeader).toByteArray();
            if (looksLikePlaylist(type, session->url) && session->target.depth < Relay::MaxPlaylistDepth) {
                // Read the whole (small) playlist, then answer with it
                // rewritten: see finishPlaylist().
                session->playlist = true;
                return;
            }
            QByteArray out = "HTTP/1.1 " + QByteArray::number(status) + ' ' + reason(status) + "\r\n";
            if (!type.isEmpty() && Net::cleanHeader("Content-Type", type))
                out += "Content-Type: " + type + "\r\n";
            const int interval = reply->rawHeader("icy-metaint").toInt();
            if (session->target.icy && interval > 0 && interval < 1 << 20)
                session->filter = std::make_unique<Relay::IcyFilter>(interval);
            if (!session->filter) {
                const QByteArray length = reply->rawHeader("Content-Length");
                if (!length.isEmpty() && Net::cleanHeader("Content-Length", length))
                    out += "Content-Length: " + length + "\r\n";
                const QByteArray contentRange = reply->rawHeader("Content-Range");
                if (!contentRange.isEmpty() && Net::cleanHeader("Content-Range", contentRange))
                    out += "Content-Range: " + contentRange + "\r\n";
                if (reply->rawHeader("Accept-Ranges").toLower() == "bytes")
                    out += "Accept-Ranges: bytes\r\n";
            }
            out += "Connection: close\r\n\r\n";
            session->client->write(out);
        };

        auto pump = [session, relay, answer] {
            QNetworkReply *reply = session->reply;
            if (!session->client)
                return;
            if (!session->answered)
                answer();
            if (!session->client || session->client->state() != QAbstractSocket::ConnectedState)
                return;
            if (session->playlist) {
                session->collected += reply->readAll();
                if (session->collected.size() > Relay::MaxPlaylist) {
                    refuse(session->client, 502);
                    reply->abort();
                }
                return;
            }
            // Backpressure: ffmpeg reads only while CymtX's ring has room,
            // so stop pulling from the network while the socket is full.
            while (session->client->bytesToWrite() < SocketHighWater && reply->bytesAvailable() > 0) {
                QByteArray chunk = reply->read(64 * 1024);
                if (session->filter) {
                    chunk = session->filter->feed(chunk);
                    const QString key = session->target.key;
                    for (const QString &title : session->filter->titles())
                        QMetaObject::invokeMethod(relay, [relay, key, title] { emit relay->streamTitle(key, title); },
                                                  Qt::QueuedConnection);
                }
                session->client->write(chunk);
            }
        };

        auto finished = [session, pump, relay] {
            QNetworkReply *reply = session->reply;
            if (!session->answered && session->client && reply->error() != QNetworkReply::NoError) {
                refuse(session->client, 502);
                return;
            }
            pump();
            if (!session->client)
                return;
            if (session->playlist) {
                finishPlaylist(relay, *session);
                return;
            }
            if (reply->bytesAvailable() == 0)
                session->client->disconnectFromHost();
        };
        auto wire = [session, socket, answer, pump, finished](QNetworkReply *reply, const QUrl &url, bool settled) {
            session->reply = reply;
            session->url = url;
            reply->setReadBufferSize(ReplyBuffer);
            connect(reply, &QNetworkReply::metaDataChanged, socket, [session, answer] {
                session->url = session->target.publicOnly ? session->url : session->reply->url();
                answer();
            });
            connect(reply, &QNetworkReply::readyRead, socket, pump);
            connect(reply, &QNetworkReply::finished, socket, finished);
            connect(socket, &QTcpSocket::bytesWritten, reply, pump);
            connect(socket, &QObject::destroyed, reply, [reply] {
                reply->abort();
                reply->deleteLater();
            });
            if (!settled)
                return;
            // openPublic() hands the reply over once its answer is in.
            answer();
            if (reply->bytesAvailable() > 0)
                pump();
            if (reply->isFinished())
                finished();
        };

        if (target.publicOnly) {
            Net::Request upstream;
            upstream.url = target.url;
            upstream.headers = headers;
            upstream.timeoutMs = 20000;  // live radio sends nothing for a while only when it is broken
            upstream.publicOnly = true;
            Net::openPublic(m_network, upstream, socket, [session, wire](QNetworkReply *reply, const QUrl &url) {
                if (!session->client) {
                    if (reply) {
                        reply->abort();
                        reply->deleteLater();
                    }
                    return;
                }
                if (!reply)
                    return refuse(session->client, 502);
                wire(reply, url, true);
            });
            return;
        }
        QNetworkRequest upstream(target.url);
        // Live radio sends nothing for a while only when it is broken.
        Net::prepare(upstream, headers, 20000);
        wire(m_network->get(upstream), target.url, false);
    });
}

void RelayServer::finishPlaylist(Relay *relay, RelaySession &session) {
    const QUrl base = session.url;
    const RelayTarget parent = session.target;
    auto publish = [relay, parent](const QUrl &url, bool icy) {
        return relay->publish(Relay::childTarget(parent, url, icy));
    };
    if (Relay::isHls(session.collected)) {
        // Every address in the playlist becomes a relay address, so the
        // segments come through CymtX too (with the same limits).
        const QByteArray body = Relay::rewriteHls(session.collected, base, [&](const QUrl &u) { return publish(u, false); });
        session.client->write("HTTP/1.1 200 OK\r\nContent-Type: application/vnd.apple.mpegurl\r\nContent-Length: " +
                              QByteArray::number(body.size()) + "\r\nConnection: close\r\n\r\n" + body);
        session.client->disconnectFromHost();
        return;
    }
    // A .pls or plain .m3u that names the real stream: send ffmpeg there,
    // through the relay again.
    const QUrl first = Relay::firstEntry(session.collected, base);
    const QString location = first.isValid() ? publish(first, session.target.icy) : QString();
    if (location.isEmpty())
        return refuse(session.client, 502);
    session.client->write("HTTP/1.1 302 Found\r\nLocation: " + location.toLatin1() +
                          "\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
    session.client->disconnectFromHost();
}

RelayTarget Relay::childTarget(const RelayTarget &parent, const QUrl &url, bool icy) {
    RelayTarget t = parent;
    t.url = url;
    t.icy = icy;
    t.depth = parent.depth + 1;
    auto port = [](const QUrl &u) { return u.port(u.scheme().toLower() == QLatin1String("https") ? 443 : 80); };
    const bool sameOrigin = url.scheme().compare(parent.url.scheme(), Qt::CaseInsensitive) == 0 &&
                            url.host().compare(parent.url.host(), Qt::CaseInsensitive) == 0 &&
                            port(url) == port(parent.url);
    if (!sameOrigin)
        t.headers.clear();
    return t;
}

bool Relay::isHls(const QByteArray &body) { return body.trimmed().startsWith("#EXTM3U") && body.contains("#EXT-X-"); }

QByteArray Relay::rewriteHls(const QByteArray &body, const QUrl &base, const std::function<QString(const QUrl &)> &publish) {
    static const QRegularExpression uriAttribute(QStringLiteral("URI=\"([^\"]*)\""));
    QByteArray out;
    for (const QByteArray &raw : body.split('\n')) {
        const QString line = QString::fromUtf8(raw).trimmed();
        if (line.isEmpty()) {
            out += '\n';
            continue;
        }
        if (line.startsWith('#')) {
            QString rewritten = line;
            bool dropped = false;
            auto matches = uriAttribute.globalMatch(line);
            while (matches.hasNext()) {
                const auto m = matches.next();
                const QUrl target = base.resolved(QUrl(m.captured(1)));
                const QString local = Net::allowedUrl(target) ? publish(target) : QString();
                if (local.isEmpty()) {
                    dropped = true;
                    break;
                }
                rewritten.replace(m.captured(0), QStringLiteral("URI=\"%1\"").arg(local));
            }
            if (!dropped)
                out += rewritten.toUtf8() + '\n';
            continue;
        }
        const QUrl target = base.resolved(QUrl(line));
        const QString local = Net::allowedUrl(target) ? publish(target) : QString();
        if (!local.isEmpty())
            out += local.toUtf8() + '\n';
    }
    return out;
}

QUrl Relay::firstEntry(const QByteArray &body, const QUrl &base) {
    for (const QByteArray &raw : body.split('\n')) {
        QString line = QString::fromUtf8(raw).trimmed();
        if (line.isEmpty() || line.startsWith('#') || line.startsWith('['))
            continue;
        // .pls: File1=http://...
        static const QRegularExpression fileKey(QStringLiteral("^File\\d+=(.*)$"), QRegularExpression::CaseInsensitiveOption);
        const auto m = fileKey.match(line);
        if (m.hasMatch())
            line = m.captured(1).trimmed();
        else if (line.contains('='))
            continue;
        if (line.contains(QRegularExpression(QStringLiteral("\\s"))))
            continue;  // words, not an address
        const QUrl url = base.resolved(QUrl(line, QUrl::StrictMode));
        if (Net::allowedUrl(url))
            return url;
    }
    return {};
}

// ---- relay ----------------------------------------------------------------

Relay *Relay::instance() {
    static Relay *relay = new Relay;
    return relay;
}

Relay::Relay() {
    m_thread = new QThread;
    m_thread->setObjectName(QStringLiteral("cymtx-relay"));
    m_server = new RelayServer(this);
    m_server->moveToThread(m_thread);
    m_thread->start();
    quint16 port = 0;
    QMetaObject::invokeMethod(m_server, [this, &port] { port = m_server->listen(); }, Qt::BlockingQueuedConnection);
    QByteArray secret(16, Qt::Uninitialized);
    for (char &c : secret)
        c = char(QRandomGenerator::system()->bounded(256));
    if (port)
        m_base = QStringLiteral("http://127.0.0.1:%1/%2/").arg(port).arg(QString::fromLatin1(secret.toHex()));
    if (QCoreApplication::instance()) {
        connect(QCoreApplication::instance(), &QCoreApplication::aboutToQuit, this, [this] {
            m_thread->quit();
            m_thread->wait(2000);
        });
    }
}

Relay::~Relay() {
    m_thread->quit();
    m_thread->wait(2000);
}

QString Relay::publish(const RelayTarget &target) {
    if (m_base.isEmpty() || !Net::allowedUrl(target.url))
        return {};
    // The upstream file's extension rides along: ffmpeg's HLS reader only
    // opens segments whose names look like media.
    QString suffix;
    const QString name = target.url.fileName();
    const int dot = name.lastIndexOf('.');
    if (dot > 0) {
        const QString ext = name.mid(dot + 1).toLower();
        static const QRegularExpression plain(QStringLiteral("^[a-z0-9]{1,5}$"));
        if (plain.match(ext).hasMatch())
            suffix = '.' + ext;
    }
    QString signature = target.url.toString(QUrl::FullyEncoded) + '\n' + target.key + (target.icy ? "\ni" : "\n") +
                        QString::number(target.depth);
    for (const auto &[n, v] : target.headers)
        signature += '\n' + QString::fromLatin1(n) + ':' + QString::fromLatin1(v);
    QMutexLocker lock(&m_lock);
    QString id = m_bySignature.value(signature);
    if (id.isEmpty()) {
        id = QString::number(++m_next);
        m_targets.insert(id, target);
        m_bySignature.insert(signature, id);
        m_signatures.insert(id, signature);
    } else {
        m_order.removeOne(id);
    }
    m_order << id;
    while (m_order.size() > MaxTargets) {
        const QString old = m_order.takeFirst();
        m_targets.remove(old);
        m_bySignature.remove(m_signatures.take(old));
    }
    return m_base + id + suffix;
}

bool Relay::lookup(const QByteArray &path, RelayTarget &out) {
    if (m_base.isEmpty())
        return false;
    const QString prefix = QUrl(m_base).path();  // "/<secret>/"
    const QString p = QString::fromLatin1(path);
    if (!p.startsWith(prefix))
        return false;
    const QString id = p.mid(prefix.size()).section('.', 0, 0);
    QMutexLocker lock(&m_lock);
    const auto it = m_targets.constFind(id);
    if (it == m_targets.constEnd())
        return false;
    out = it.value();
    return true;
}
