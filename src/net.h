#pragma once

#include <QByteArray>
#include <QHostAddress>
#include <QList>
#include <QObject>
#include <QPair>
#include <QString>
#include <QUrl>
#include <functional>

class QNetworkAccessManager;
class QNetworkReply;
class QNetworkRequest;

// Every web request CymtX makes goes through here, so each one has the same
// limits: http or https only, a transfer timeout, a cap on how much is read,
// at most five redirects and never from https down to http.
namespace Net {

using Headers = QList<QPair<QByteArray, QByteArray>>;

struct Request {
    QUrl url;
    Headers headers;
    QByteArray method = "GET";
    QByteArray body;
    QByteArray contentType;
    qint64 maxBytes = 4 << 20;
    int timeoutMs = 15000;
    // The address came from a public listing or feed (radio, podcasts, an
    // app's cover art), not from the user: it goes through openPublic().
    bool publicOnly = false;
};

struct Reply {
    int status = 0;
    QByteArray body;
    QString error;
    QUrl finalUrl;
    QByteArray contentType;
    bool ok() const { return error.isEmpty() && status >= 200 && status < 300; }
};

// "CymtX/<version> (+https://github.com/Tiedeyez/cymtx)"
QByteArray userAgent();

// http(s) with a host, and no user:password@ in it.
bool allowedUrl(const QUrl &url);

// An address on the public internet: false for loopback, private (10/8,
// 172.16/12, 192.168/16, fc00::/7), link-local, CGNAT/Tailscale (100.64/10),
// multicast, reserved and unspecified addresses, also when written as an
// IPv4-mapped, NAT64 or 6to4 IPv6 address.
bool publicAddress(const QHostAddress &address);
// What can be told from the address alone: false for localhost, *.local and
// a literal address that isn't a publicAddress(). A name passes here; what it
// resolves to is checked by openPublic().
bool publicHost(const QUrl &url);
// The tests' servers all listen on 127.0.0.1; they allow loopback addresses.
void allowLocalSources(bool allowed);
// Tests only: answers name lookups in place of DNS.
void setResolverForTests(std::function<QList<QHostAddress>(const QString &host)> resolver);

// A header value can't carry a line break into the request.
bool cleanHeader(const QByteArray &name, const QByteArray &value);

// Applies the limits above to a request built elsewhere (the relay uses it)
// for an address the user gave. Not for a publicOnly one: see openPublic().
void prepare(QNetworkRequest &request, const Headers &headers, int timeoutMs);

// A publicOnly request. The host of the address, and of every redirect, is
// looked up; every address it names must be a publicAddress(), and the
// connection goes to one of those checked addresses (the name still goes in
// the Host header and the TLS check), so a second, different DNS answer
// can't send it anywhere else. Redirects are followed here: at most five,
// never from https down to http, never off a signed-in server's origin.
// `ready` runs on `context`'s thread with the first answer that isn't a
// redirect (it may already be finished) and the address it came from, or
// with a null reply if the request was refused.
void openPublic(QNetworkAccessManager *network, const Request &request, QObject *context,
                std::function<void(QNetworkReply *reply, const QUrl &url)> ready);

// GUI thread: one shared manager.
QNetworkAccessManager *manager();

// Asynchronous; `done` runs on the thread of `context`, and never runs if
// `context` is gone first.
void fetch(const Request &request, QObject *context, std::function<void(const Reply &)> done);

// For worker threads (covers): its own manager and event loop.
Reply fetchBlocking(const Request &request);

// An error message with every web address cut to its host: no path, no
// query (where a token may be), no user name.
QString scrub(const QString &message);

// Percent-encodes a query value.
QString encode(const QString &value);

} // namespace Net
