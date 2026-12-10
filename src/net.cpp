#include "net.h"

#include <QCoreApplication>
#include <QEventLoop>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPointer>
#include <QRegularExpression>
#include <QTimer>

namespace Net {

QByteArray userAgent() {
    QString version = QCoreApplication::applicationVersion();
    if (version.isEmpty())
        version = QStringLiteral("dev");
    return QStringLiteral("CymtX/%1 (+https://github.com/Tiedeyez/cymtx)").arg(version).toUtf8();
}

bool allowedUrl(const QUrl &url) {
    const QString scheme = url.scheme().toLower();
    return url.isValid() && (scheme == QLatin1String("https") || scheme == QLatin1String("http")) &&
           !url.host().isEmpty() && url.userInfo().isEmpty();
}

bool cleanHeader(const QByteArray &name, const QByteArray &value) {
    if (name.isEmpty() || name.size() > 128 || value.size() > 8192)
        return false;
    for (char c : name)
        if (!(QChar::isLetterOrNumber(uchar(c)) || c == '-' || c == '_'))
            return false;
    for (char c : value)
        if (c == '\r' || c == '\n' || c == '\0')
            return false;
    return true;
}

void prepare(QNetworkRequest &request, const Headers &headers, int timeoutMs) {
    // Qt copies the headers onto every redirect, so a request that signs in
    // to a server may only be redirected within that server's origin.
    // Anything else (podcast trackers) may still hop between hosts.
    bool signedIn = false;
    for (const auto &header : headers) {
        const QByteArray lower = header.first.toLower();
        if (lower == "authorization" || lower == "x-plex-token" || lower == "x-emby-token")
            signedIn = true;
    }
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                         signedIn ? QNetworkRequest::SameOriginRedirectPolicy
                                  : QNetworkRequest::NoLessSafeRedirectPolicy);
    request.setMaximumRedirectsAllowed(5);
    request.setTransferTimeout(timeoutMs);
    request.setHeader(QNetworkRequest::UserAgentHeader, userAgent());
    for (const auto &[name, value] : headers)
        if (cleanHeader(name, value))
            request.setRawHeader(name, value);
}

QNetworkAccessManager *manager() {
    static QNetworkAccessManager *shared = [] {
        auto *m = new QNetworkAccessManager(QCoreApplication::instance());
        m->setAutoDeleteReplies(false);
        return m;
    }();
    return shared;
}

namespace {

QNetworkReply *start(QNetworkAccessManager *network, const Request &r) {
    QNetworkRequest request(r.url);
    prepare(request, r.headers, r.timeoutMs);
    if (!r.contentType.isEmpty())
        request.setHeader(QNetworkRequest::ContentTypeHeader, r.contentType);
    QNetworkReply *reply = r.method == "GET" ? network->get(request)
                           : r.method == "POST" ? network->post(request, r.body)
                                                : network->sendCustomRequest(request, r.method, r.body);
    const qint64 cap = r.maxBytes;
    QObject::connect(reply, &QNetworkReply::downloadProgress, reply, [reply, cap](qint64 received, qint64 total) {
        if (received > cap || total > cap) {
            reply->setProperty("cymtxOversize", true);
            reply->abort();
        }
    });
    return reply;
}

Reply finish(QNetworkReply *reply, qint64 cap) {
    Reply out;
    out.status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    out.finalUrl = reply->url();
    out.contentType = reply->header(QNetworkRequest::ContentTypeHeader).toByteArray();
    if (reply->property("cymtxOversize").toBool())
        out.error = QCoreApplication::translate("Net", "The answer was too large.");
    else if (reply->error() != QNetworkReply::NoError && out.status == 0)
        out.error = scrub(reply->errorString());
    else
        out.body = reply->read(cap + 1);
    if (out.body.size() > cap) {
        out.body.clear();
        out.error = QCoreApplication::translate("Net", "The answer was too large.");
    }
    if (out.error.isEmpty() && (out.status < 200 || out.status >= 300))
        out.error = QCoreApplication::translate("Net", "The server answered %1.").arg(out.status);
    return out;
}

} // namespace

QString scrub(const QString &message) {
    // Qt names the whole address in its errors, query and all, and a
    // Subsonic query carries the signed token. Only scheme and host remain.
    static const QRegularExpression address(QStringLiteral("(?:https?|wss?)://[^\\s'\"<>]+"),
                                            QRegularExpression::CaseInsensitiveOption);
    QString out = message;
    out.replace(address, QStringLiteral("(address)"));
    auto it = address.globalMatch(message);
    QStringList hosts;
    while (it.hasNext()) {
        const QUrl url(it.next().captured(0));
        if (url.isValid() && !url.host().isEmpty())
            hosts << url.host();
    }
    if (!hosts.isEmpty())
        out.replace(QStringLiteral("(address)"), hosts.first());
    return out.left(300);
}

namespace {

Reply refused() {
    Reply out;
    out.error = QCoreApplication::translate("Net", "That address isn't a web address CymtX will open.");
    return out;
}

} // namespace

void fetch(const Request &request, QObject *context, std::function<void(const Reply &)> done) {
    if (!allowedUrl(request.url)) {
        QPointer<QObject> guard(context);
        QTimer::singleShot(0, context, [guard, done] {
            if (guard)
                done(refused());
        });
        return;
    }
    QNetworkReply *reply = start(manager(), request);
    QPointer<QObject> guard(context);
    const qint64 cap = request.maxBytes;
    QObject::connect(reply, &QNetworkReply::finished, context, [reply, guard, done, cap] {
        const Reply out = finish(reply, cap);
        reply->deleteLater();
        if (guard)
            done(out);
    });
}

Reply fetchBlocking(const Request &request) {
    if (!allowedUrl(request.url))
        return refused();
    QNetworkAccessManager network;
    QEventLoop loop;
    QNetworkReply *reply = start(&network, request);
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    loop.exec();
    const Reply out = finish(reply, request.maxBytes);
    delete reply;
    return out;
}

QString encode(const QString &value) { return QString::fromUtf8(QUrl::toPercentEncoding(value)); }

} // namespace Net
