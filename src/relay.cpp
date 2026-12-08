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
        RelayTarget target;
        if (!m_relay->lookup(request[1], target))
            return refuse(socket, 404);
        QByteArray range;
        for (const QByteArray &line : lines.mid(1)) {
            const int colon = line.indexOf(':');
            if (colon > 0 && line.left(colon).trimmed().toLower() == "range")
                range = line.mid(colon + 1).trimmed();
        }

        QNetworkRequest upstream(target.url);
        Net::Headers headers = target.headers;
        if (!range.isEmpty() && !target.icy)
            headers.append(qMakePair(QByteArray("Range"), range));
        if (target.icy)
            headers.append(qMakePair(QByteArray("Icy-MetaData"), QByteArray("1")));
        // Live radio sends nothing for a while only when it is broken.
        Net::prepare(upstream, headers, 20000);
        QNetworkReply *reply = m_network->get(upstream);
        reply->setReadBufferSize(ReplyBuffer);
        QPointer<QTcpSocket> client(socket);
        auto filter = std::make_shared<std::unique_ptr<Relay::IcyFilter>>();
        auto answered = std::make_shared<bool>(false);
        const QString key = target.key;

        auto answer = [reply, client, filter, answered, target] {
            if (*answered || !client)
                return;
            *answered = true;
            const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            if (status < 200 || status >= 300) {
                refuse(client, status == 416 ? 416 : status == 404 ? 404 : 502);
                reply->abort();
                return;
            }
            QByteArray out = "HTTP/1.1 " + QByteArray::number(status) + ' ' + reason(status) + "\r\n";
            const QByteArray type = reply->header(QNetworkRequest::ContentTypeHeader).toByteArray();
            if (!type.isEmpty() && Net::cleanHeader("Content-Type", type))
                out += "Content-Type: " + type + "\r\n";
            const int interval = reply->rawHeader("icy-metaint").toInt();
            if (target.icy && interval > 0 && interval < 1 << 20)
                *filter = std::make_unique<Relay::IcyFilter>(interval);
            if (!*filter) {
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
            client->write(out);
        };

        auto pump = [this, reply, client, filter, answered, answer, key] {
            if (!client)
                return;
            if (!*answered)
                answer();
            if (!client || client->state() != QAbstractSocket::ConnectedState)
                return;
            // Backpressure: ffmpeg reads only while CymtX's ring has room,
            // so stop pulling from the network while the socket is full.
            while (client->bytesToWrite() < SocketHighWater && reply->bytesAvailable() > 0) {
                QByteArray chunk = reply->read(64 * 1024);
                if (*filter) {
                    chunk = (*filter)->feed(chunk);
                    for (const QString &title : (*filter)->titles())
                        QMetaObject::invokeMethod(m_relay, [r = m_relay, key, title] { emit r->streamTitle(key, title); },
                                                  Qt::QueuedConnection);
                }
                client->write(chunk);
            }
        };

        connect(reply, &QNetworkReply::metaDataChanged, socket, answer);
        connect(reply, &QNetworkReply::readyRead, socket, pump);
        connect(socket, &QTcpSocket::bytesWritten, reply, pump);
        connect(reply, &QNetworkReply::finished, socket, [reply, client, pump, answered] {
            if (!*answered && client && reply->error() != QNetworkReply::NoError) {
                refuse(client, 502);
            } else {
                pump();
                if (client && reply->bytesAvailable() == 0)
                    client->disconnectFromHost();
            }
        });
        connect(socket, &QObject::destroyed, reply, [reply] {
            reply->abort();
            reply->deleteLater();
        });
    });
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
    QMutexLocker lock(&m_lock);
    const QString id = QString::number(++m_next);
    m_targets.insert(id, target);
    m_order << id;
    while (m_order.size() > MaxTargets)
        m_targets.remove(m_order.takeFirst());
    return m_base + id;
}

bool Relay::lookup(const QByteArray &path, RelayTarget &out) {
    if (m_base.isEmpty())
        return false;
    const QString prefix = QUrl(m_base).path();  // "/<secret>/"
    const QString p = QString::fromLatin1(path);
    if (!p.startsWith(prefix))
        return false;
    QMutexLocker lock(&m_lock);
    const auto it = m_targets.constFind(p.mid(prefix.size()));
    if (it == m_targets.constEnd())
        return false;
    out = it.value();
    return true;
}
