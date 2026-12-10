#include "net.h"

#include <QCoreApplication>
#include <QEventLoop>
#include <QHostAddress>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPointer>
#include <QRegularExpression>
#include <QTimer>
#include <atomic>
#include <memory>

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

namespace {
std::atomic<bool> localAllowed{false};
}

void allowLocalSources(bool allowed) { localAllowed = allowed; }

bool publicHost(const QUrl &url) {
    if (localAllowed)
        return true;
    QString host = url.host().toLower();
    while (host.endsWith('.'))
        host.chop(1);
    if (host.isEmpty() || host == QLatin1String("localhost") || host.endsWith(QLatin1String(".localhost")) ||
        host.endsWith(QLatin1String(".local")))
        return false;
    QHostAddress address;
    if (!address.setAddress(host)) {
        // A name. One ending in a number is an address written another way
        // (2130706433, 0x7f.1), which the resolver reads as one.
        static const QRegularExpression numeric(QStringLiteral("^(0x[0-9a-f]*|[0-9]+)$"));
        return !numeric.match(host.section('.', -1)).hasMatch();
    }
    bool v4 = false;
    const quint32 ip4 = address.toIPv4Address(&v4);  // ::ffff:127.0.0.1 too
    if (v4)
        address = QHostAddress(ip4);
    static const QList<QPair<QHostAddress, int>> blocked = [] {
        QList<QPair<QHostAddress, int>> nets;
        for (const char *net : {"0.0.0.0/8", "10.0.0.0/8", "100.64.0.0/10", "127.0.0.0/8", "169.254.0.0/16",
                                "172.16.0.0/12", "192.168.0.0/16", "::/128", "::1/128", "fc00::/7", "fe80::/10"})
            nets << QHostAddress::parseSubnet(QString::fromLatin1(net));
        return nets;
    }();
    for (const auto &net : blocked)
        if (address.isInSubnet(net))
            return false;
    return true;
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

void prepare(QNetworkRequest &request, const Headers &headers, int timeoutMs, bool publicOnly) {
    // Qt copies the headers onto every redirect, so a request that signs in
    // to a server may only be redirected within that server's origin.
    // Anything else (podcast trackers) may still hop between hosts; for an
    // address from a listing, each hop is checked by checkRedirects().
    bool signedIn = false;
    for (const auto &header : headers) {
        const QByteArray lower = header.first.toLower();
        if (lower == "authorization" || lower == "x-plex-token" || lower == "x-emby-token")
            signedIn = true;
    }
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                         signedIn     ? QNetworkRequest::SameOriginRedirectPolicy
                         : publicOnly ? QNetworkRequest::UserVerifiedRedirectPolicy
                                      : QNetworkRequest::NoLessSafeRedirectPolicy);
    request.setMaximumRedirectsAllowed(5);
    request.setTransferTimeout(timeoutMs);
    request.setHeader(QNetworkRequest::UserAgentHeader, userAgent());
    for (const auto &[name, value] : headers)
        if (cleanHeader(name, value))
            request.setRawHeader(name, value);
}

void checkRedirects(QNetworkReply *reply) {
    if (reply->request().attribute(QNetworkRequest::RedirectPolicyAttribute).toInt() !=
        QNetworkRequest::UserVerifiedRedirectPolicy)
        return;
    // A public address may still redirect to http://192.168.1.1/: every hop
    // gets the same check, and never goes from https down to http.
    auto from = std::make_shared<QUrl>(reply->request().url());
    QObject::connect(reply, &QNetworkReply::redirected, reply, [reply, from](const QUrl &to) {
        const bool downgrade = from->scheme().compare(QLatin1String("https"), Qt::CaseInsensitive) == 0 &&
                               to.scheme().compare(QLatin1String("https"), Qt::CaseInsensitive) != 0;
        if (downgrade || !allowedUrl(to) || !publicHost(to)) {
            reply->abort();
            return;
        }
        *from = to;
        emit reply->redirectAllowed();
    });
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
    prepare(request, r.headers, r.timeoutMs, r.publicOnly);
    if (!r.contentType.isEmpty())
        request.setHeader(QNetworkRequest::ContentTypeHeader, r.contentType);
    QNetworkReply *reply = r.method == "GET" ? network->get(request)
                           : r.method == "POST" ? network->post(request, r.body)
                                                : network->sendCustomRequest(request, r.method, r.body);
    checkRedirects(reply);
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

bool refuses(const Request &request) {
    return !allowedUrl(request.url) || (request.publicOnly && !publicHost(request.url));
}

} // namespace

void fetch(const Request &request, QObject *context, std::function<void(const Reply &)> done) {
    if (refuses(request)) {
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
    if (refuses(request))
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
