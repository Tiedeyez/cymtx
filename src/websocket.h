#pragma once

#include <QByteArray>
#include <QObject>
#include <QTcpSocket>
#include <QTimer>

// The smallest WebSocket client (RFC 6455) CymtX needs: text messages to and
// from a server on this computer (Spotify Soloist's local control socket).
// Loopback only; masked frames out, fragmented and control frames in, pings
// answered, one message at most 1 MiB.
class WebSocket : public QObject {
    Q_OBJECT
public:
    explicit WebSocket(QObject *parent = nullptr);

    // Loopback addresses only; anything else fails at once.
    void open(const QString &host, quint16 port, const QString &path = QStringLiteral("/"));
    void sendText(const QByteArray &utf8);
    void close();
    bool connected() const { return m_open; }

    static constexpr qint64 MaxMessage = 1 << 20;
    // The Sec-WebSocket-Accept a server must answer for `key`.
    static QByteArray acceptFor(const QByteArray &key);
    // One masked client frame (exposed for tests).
    static QByteArray frame(quint8 opcode, const QByteArray &payload, quint32 mask);

signals:
    void opened();
    void text(const QByteArray &utf8);
    void closed(const QString &why);

private:
    void readHandshake();
    void readFrames();
    void fail(const QString &why);

    QTcpSocket m_socket;
    QByteArray m_key, m_request, m_buffer, m_message;
    bool m_handshaken = false, m_open = false;
    quint8 m_messageOpcode = 0;
    QTimer m_deadline;
};
