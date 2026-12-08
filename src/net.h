#pragma once

#include <QByteArray>
#include <QList>
#include <QObject>
#include <QPair>
#include <QString>
#include <QUrl>
#include <functional>

class QNetworkAccessManager;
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

// A header value can't carry a line break into the request.
bool cleanHeader(const QByteArray &name, const QByteArray &value);

// Applies the limits above to a request built elsewhere (the relay uses it).
void prepare(QNetworkRequest &request, const Headers &headers, int timeoutMs);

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
