#pragma once

#include <QByteArray>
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
    // app's cover art), not from the user: it and every redirect must be a
    // publicHost().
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

// Not this computer or the home network: false for localhost, *.local and
// loopback, private (10/8, 172.16/12, 192.168/16, fc00::/7), link-local,
// CGNAT/Tailscale (100.64/10) and unspecified addresses.
bool publicHost(const QUrl &url);
// The tests' servers all listen on 127.0.0.1; they turn the check off.
void allowLocalSources(bool allowed);

// A header value can't carry a line break into the request.
bool cleanHeader(const QByteArray &name, const QByteArray &value);

// Applies the limits above to a request built elsewhere (the relay uses it).
// A publicOnly request's redirects wait for checkRedirects() on its reply.
void prepare(QNetworkRequest &request, const Headers &headers, int timeoutMs, bool publicOnly = false);
void checkRedirects(QNetworkReply *reply);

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
