#include "websocket.h"

#include <QCryptographicHash>
#include <QHostAddress>
#include <QRandomGenerator>

WebSocket::WebSocket(QObject *parent) : QObject(parent) {
    m_deadline.setSingleShot(true);
    connect(&m_deadline, &QTimer::timeout, this, [this] { fail(QStringLiteral("no answer")); });
    connect(&m_socket, &QTcpSocket::connected, this, [this] { m_socket.write(m_request); });
    connect(&m_socket, &QTcpSocket::readyRead, this, [this] {
        m_buffer += m_socket.readAll();
        if (!m_handshaken)
            readHandshake();
        if (m_handshaken)
            readFrames();
    });
    connect(&m_socket, &QTcpSocket::disconnected, this, [this] { fail(QStringLiteral("closed")); });
    connect(&m_socket, &QTcpSocket::errorOccurred, this, [this] { fail(m_socket.errorString()); });
}

QByteArray WebSocket::acceptFor(const QByteArray &key) {
    return QCryptographicHash::hash(key + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11", QCryptographicHash::Sha1).toBase64();
}

void WebSocket::open(const QString &host, quint16 port, const QString &path) {
    const QHostAddress address(host);
    if (!address.isLoopback() || port == 0) {
        QTimer::singleShot(0, this, [this] { fail(QStringLiteral("not a local address")); });
        return;
    }
    QByteArray nonce(16, Qt::Uninitialized);
    for (char &c : nonce)
        c = char(QRandomGenerator::system()->bounded(256));
    m_key = nonce.toBase64();
    m_request = "GET " + path.toLatin1() + " HTTP/1.1\r\nHost: " + host.toLatin1() + ':' + QByteArray::number(port) +
            "\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Key: " + m_key +
            "\r\nSec-WebSocket-Version: 13\r\n\r\n";
    m_buffer.clear();
    m_message.clear();
    m_handshaken = m_open = false;
    m_deadline.start(5000);
    m_socket.connectToHost(address, port);
}

void WebSocket::readHandshake() {
    const int end = m_buffer.indexOf("\r\n\r\n");
    if (end < 0) {
        if (m_buffer.size() > 8192)
            fail(QStringLiteral("bad handshake"));
        return;
    }
    const QByteArray head = m_buffer.left(end);
    m_buffer = m_buffer.mid(end + 4);
    bool upgraded = head.startsWith("HTTP/1.1 101");
    bool accepted = false;
    for (const QByteArray &line : head.split('\n')) {
        const int colon = line.indexOf(':');
        if (colon > 0 && line.left(colon).trimmed().toLower() == "sec-websocket-accept")
            accepted = line.mid(colon + 1).trimmed() == acceptFor(m_key);
    }
    if (!upgraded || !accepted) {
        fail(QStringLiteral("the server refused the WebSocket"));
        return;
    }
    m_handshaken = m_open = true;
    m_deadline.stop();
    emit opened();
}

QByteArray WebSocket::frame(quint8 opcode, const QByteArray &payload, quint32 mask) {
    QByteArray out;
    out += char(0x80 | (opcode & 0x0f));
    const qint64 n = payload.size();
    if (n < 126) {
        out += char(0x80 | n);
    } else if (n < 65536) {
        out += char(0x80 | 126);
        out += char((n >> 8) & 0xff);
        out += char(n & 0xff);
    } else {
        out += char(0x80 | 127);
        for (int i = 7; i >= 0; --i)
            out += char((n >> (8 * i)) & 0xff);
    }
    const char key[4] = {char(mask >> 24), char(mask >> 16), char(mask >> 8), char(mask)};
    out.append(key, 4);
    for (qint64 i = 0; i < n; ++i)
        out += char(payload[i] ^ key[i % 4]);
    return out;
}

void WebSocket::sendText(const QByteArray &utf8) {
    if (m_open)
        m_socket.write(frame(0x1, utf8, QRandomGenerator::system()->generate()));
}

void WebSocket::close() {
    if (m_open)
        m_socket.write(frame(0x8, {}, QRandomGenerator::system()->generate()));
    m_open = false;
    m_socket.disconnectFromHost();
}

void WebSocket::readFrames() {
    while (m_buffer.size() >= 2) {
        const quint8 b0 = quint8(m_buffer[0]), b1 = quint8(m_buffer[1]);
        const bool fin = b0 & 0x80;
        const quint8 opcode = b0 & 0x0f;
        const bool masked = b1 & 0x80;
        qint64 length = b1 & 0x7f;
        int at = 2;
        if (length == 126) {
            if (m_buffer.size() < 4)
                return;
            length = (quint8(m_buffer[2]) << 8) | quint8(m_buffer[3]);
            at = 4;
        } else if (length == 127) {
            if (m_buffer.size() < 10)
                return;
            length = 0;
            for (int i = 0; i < 8; ++i)
                length = (length << 8) | quint8(m_buffer[2 + i]);
            at = 10;
        }
        if (length < 0 || length > MaxMessage) {
            fail(QStringLiteral("message too large"));
            return;
        }
        const int maskAt = at;
        if (masked)
            at += 4;
        if (m_buffer.size() < at + length)
            return;
        QByteArray payload = m_buffer.mid(at, length);
        if (masked)
            for (qint64 i = 0; i < length; ++i)
                payload[i] = char(payload[i] ^ m_buffer[maskAt + i % 4]);
        m_buffer.remove(0, at + length);
        if (opcode == 0x8) {  // close
            fail(QStringLiteral("closed by the server"));
            return;
        }
        if (opcode == 0x9) {  // ping
            m_socket.write(frame(0xA, payload, QRandomGenerator::system()->generate()));
            continue;
        }
        if (opcode == 0xA)
            continue;  // pong
        if (opcode == 0x1 || opcode == 0x2)
            m_messageOpcode = opcode, m_message = payload;
        else if (opcode == 0x0)
            m_message += payload;
        else {
            fail(QStringLiteral("unknown frame"));
            return;
        }
        if (m_message.size() > MaxMessage) {
            fail(QStringLiteral("message too large"));
            return;
        }
        if (fin) {
            if (m_messageOpcode == 0x1)
                emit text(m_message);
            m_message.clear();
        }
    }
}

void WebSocket::fail(const QString &why) {
    const bool was = m_open || m_socket.state() != QAbstractSocket::UnconnectedState;
    m_open = false;
    m_handshaken = false;
    m_deadline.stop();
    if (m_socket.state() != QAbstractSocket::UnconnectedState)
        m_socket.abort();
    if (was)
        emit closed(why);
}
