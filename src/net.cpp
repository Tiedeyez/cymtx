#include "net.h"

#include <QCoreApplication>
#include <QEventLoop>
#include <QHostAddress>
#include <QHostInfo>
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

bool publicAddress(const QHostAddress &given) {
    QHostAddress address = given;
    address.setScopeId(QString());
    bool v4 = false;
    const quint32 ip4 = address.toIPv4Address(&v4);  // ::ffff:127.0.0.1 too
    if (v4) {
        address = QHostAddress(ip4);
    } else if (address.protocol() == QAbstractSocket::IPv6Protocol) {
        // NAT64 (64:ff9b::/96) and 6to4 (2002::/16) carry an IPv4 address
        // that the gateway connects to: that one is the one checked.
        const Q_IPV6ADDR b = address.toIPv6Address();
        static const QHostAddress nat64 = QHostAddress::parseSubnet(QStringLiteral("64:ff9b::/96")).first;
        static const QHostAddress sixToFour = QHostAddress::parseSubnet(QStringLiteral("2002::/16")).first;
        if (address.isInSubnet(nat64, 96))
            return publicAddress(QHostAddress(quint32(b[12]) << 24 | quint32(b[13]) << 16 | quint32(b[14]) << 8 | b[15]));
        if (address.isInSubnet(sixToFour, 16))
            return publicAddress(QHostAddress(quint32(b[2]) << 24 | quint32(b[3]) << 16 | quint32(b[4]) << 8 | b[5]));
    }
    if (localAllowed && address.isLoopback())
        return true;  // the tests' servers
    static const QList<QPair<QHostAddress, int>> blocked = [] {
        QList<QPair<QHostAddress, int>> nets;
        for (const char *net : {"0.0.0.0/8", "10.0.0.0/8", "100.64.0.0/10", "127.0.0.0/8", "169.254.0.0/16",
                                "172.16.0.0/12", "192.0.0.0/24", "192.168.0.0/16", "198.18.0.0/15", "224.0.0.0/4",
                                "240.0.0.0/4", "::/128", "::1/128", "fc00::/7", "fe80::/10", "fec0::/10", "ff00::/8"})
            nets << QHostAddress::parseSubnet(QString::fromLatin1(net));
        return nets;
    }();
    if (address.isNull())
        return false;
    for (const auto &net : blocked)
        if (address.isInSubnet(net))
            return false;
    return true;
}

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
        // A name: openPublic() checks what it resolves to. One ending in a
        // number is an address written another way (2130706433, 0x7f.1),
        // which the resolver reads as one.
        static const QRegularExpression numeric(QStringLiteral("^(0x[0-9a-f]*|[0-9]+)$"));
        return !numeric.match(host.section('.', -1)).hasMatch();
    }
    return publicAddress(address);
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

namespace {
bool signsIn(const Headers &headers) {
    for (const auto &header : headers) {
        const QByteArray lower = header.first.toLower();
        if (lower == "authorization" || lower == "x-plex-token" || lower == "x-emby-token")
            return true;
    }
    return false;
}

int defaultPort(const QUrl &url) { return url.scheme().compare(QLatin1String("https"), Qt::CaseInsensitive) == 0 ? 443 : 80; }

bool sameOrigin(const QUrl &a, const QUrl &b) {
    return a.scheme().compare(b.scheme(), Qt::CaseInsensitive) == 0 && a.host().compare(b.host(), Qt::CaseInsensitive) == 0 &&
           a.port(defaultPort(a)) == b.port(defaultPort(b));
}
} // namespace

void prepare(QNetworkRequest &request, const Headers &headers, int timeoutMs) {
    // Qt copies the headers onto every redirect, so a request that signs in
    // to a server may only be redirected within that server's origin.
    // Anything else (podcast trackers) may still hop between hosts. An
    // address from a listing never comes here: see openPublic().
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                         signsIn(headers) ? QNetworkRequest::SameOriginRedirectPolicy
                                          : QNetworkRequest::NoLessSafeRedirectPolicy);
    request.setMaximumRedirectsAllowed(5);
    request.setTransferTimeout(timeoutMs);
    request.setHeader(QNetworkRequest::UserAgentHeader, userAgent());
    for (const auto &[name, value] : headers)
        if (cleanHeader(name, value))
            request.setRawHeader(name, value);
}

// ---- requests to addresses from a listing ---------------------------------

namespace {

std::function<QList<QHostAddress>(const QString &)> testResolver;

// Every address the name resolves to, or none if it doesn't resolve.
void lookup(const QString &host, QObject *context, std::function<void(const QList<QHostAddress> &)> done) {
    QHostAddress literal;
    if (literal.setAddress(host)) {
        QTimer::singleShot(0, context, [done, literal] { done({literal}); });
        return;
    }
    if (testResolver) {
        const auto resolve = testResolver;
        QTimer::singleShot(0, context, [done, resolve, host] { done(resolve(host)); });
        return;
    }
    QHostInfo::lookupHost(host, context, [done](const QHostInfo &info) {
        done(info.error() == QHostInfo::NoError ? info.addresses() : QList<QHostAddress>{});
    });
}

bool allPublic(const QList<QHostAddress> &addresses) {
    if (addresses.isEmpty())
        return false;
    for (const QHostAddress &address : addresses)
        if (!publicAddress(address))
            return false;
    return true;
}

// The request goes to `address` itself; the name stays in the Host header
// and in the TLS check (SNI and the certificate), so nothing resolves it again.
QNetworkRequest pinned(const Request &r, const QUrl &url, const QHostAddress &address) {
    QUrl wire = url;
    wire.setHost(address.toString());
    QNetworkRequest request(wire);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    request.setAttribute(QNetworkRequest::Http2AllowedAttribute, false);
    request.setTransferTimeout(r.timeoutMs);
    request.setHeader(QNetworkRequest::UserAgentHeader, userAgent());
    for (const auto &[name, value] : r.headers)
        if (cleanHeader(name, value) && name.toLower() != "host")
            request.setRawHeader(name, value);
    if (!r.contentType.isEmpty())
        request.setHeader(QNetworkRequest::ContentTypeHeader, r.contentType);
    QByteArray host = url.host(QUrl::FullyEncoded).toLatin1();
    if (host.contains(':'))
        host = '[' + host + ']';
    if (url.port() != -1)
        host += ':' + QByteArray::number(url.port());
    request.setRawHeader("Host", host);
    if (url.scheme().compare(QLatin1String("https"), Qt::CaseInsensitive) == 0)
        request.setPeerVerifyName(url.host());
    return request;
}

constexpr int MaxRedirects = 5;

void hop(QNetworkAccessManager *network, const Request &r, const QUrl &url, int redirects, QObject *context,
         const std::function<void(QNetworkReply *, const QUrl &)> &ready) {
    if (!allowedUrl(url) || !publicHost(url)) {
        QTimer::singleShot(0, context, [ready, url] { ready(nullptr, url); });
        return;
    }
    QPointer<QNetworkAccessManager> guard(network);
    lookup(url.host(), context, [guard, r, url, redirects, context, ready](const QList<QHostAddress> &addresses) {
        if (!guard || !allPublic(addresses)) {
            ready(nullptr, url);
            return;
        }
        const QNetworkRequest request = pinned(r, url, addresses.first());
        QNetworkReply *reply = r.method == "GET"    ? guard->get(request)
                               : r.method == "POST" ? guard->post(request, r.body)
                                                    : guard->sendCustomRequest(request, r.method, r.body);
        QObject::connect(context, &QObject::destroyed, reply, [reply] {
            reply->abort();
            reply->deleteLater();
        });
        auto settled = std::make_shared<bool>(false);
        auto settle = [guard, r, url, redirects, context, ready, reply, settled] {
            if (*settled)
                return;
            *settled = true;
            const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            const QByteArray location = reply->rawHeader("Location");
            const bool redirect = (status == 301 || status == 302 || status == 303 || status == 307 || status == 308) &&
                                  !location.isEmpty();
            if (!redirect) {
                ready(reply, url);
                return;
            }
            reply->abort();
            reply->deleteLater();
            const QUrl next = url.resolved(QUrl::fromEncoded(location));
            const bool downgrade = url.scheme().compare(QLatin1String("https"), Qt::CaseInsensitive) == 0 &&
                                   next.scheme().compare(QLatin1String("https"), Qt::CaseInsensitive) != 0;
            if (!guard || redirects >= MaxRedirects || downgrade || (signsIn(r.headers) && !sameOrigin(url, next))) {
                ready(nullptr, next);
                return;
            }
            Request again = r;
            if (status != 307 && status != 308 && r.method != "GET" && r.method != "HEAD") {
                again.method = "GET";
                again.body.clear();
                again.contentType.clear();
            }
            hop(guard, again, next, redirects + 1, context, ready);
        };
        QObject::connect(reply, &QNetworkReply::metaDataChanged, context, settle);
        QObject::connect(reply, &QNetworkReply::finished, context, settle);
    });
}

} // namespace

void setResolverForTests(std::function<QList<QHostAddress>(const QString &host)> resolver) {
    testResolver = std::move(resolver);
}

void openPublic(QNetworkAccessManager *network, const Request &request, QObject *context,
                std::function<void(QNetworkReply *reply, const QUrl &url)> ready) {
    hop(network, request, request.url, 0, context, ready);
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

void capSize(QNetworkReply *reply, qint64 cap) {
    QObject::connect(reply, &QNetworkReply::downloadProgress, reply, [reply, cap](qint64 received, qint64 total) {
        if (received > cap || total > cap) {
            reply->setProperty("cymtxOversize", true);
            reply->abort();
        }
    });
}

QNetworkReply *start(QNetworkAccessManager *network, const Request &r) {
    QNetworkRequest request(r.url);
    prepare(request, r.headers, r.timeoutMs);
    if (!r.contentType.isEmpty())
        request.setHeader(QNetworkRequest::ContentTypeHeader, r.contentType);
    QNetworkReply *reply = r.method == "GET" ? network->get(request)
                           : r.method == "POST" ? network->post(request, r.body)
                                                : network->sendCustomRequest(request, r.method, r.body);
    capSize(reply, r.maxBytes);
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
    QPointer<QObject> guard(context);
    const qint64 cap = request.maxBytes;
    if (request.publicOnly) {
        openPublic(manager(), request, context, [guard, done, cap, context](QNetworkReply *reply, const QUrl &url) {
            if (!reply) {
                if (guard)
                    done(refused());
                return;
            }
            capSize(reply, cap);
            auto complete = [reply, guard, done, cap, url] {
                Reply out = finish(reply, cap);
                out.finalUrl = url;
                reply->deleteLater();
                if (guard)
                    done(out);
            };
            if (reply->isFinished())
                complete();
            else
                QObject::connect(reply, &QNetworkReply::finished, context, complete);
        });
        return;
    }
    QNetworkReply *reply = start(manager(), request);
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
    if (request.publicOnly) {
        QObject context;
        Reply out;
        openPublic(&network, request, &context, [&](QNetworkReply *reply, const QUrl &url) {
            if (!reply) {
                out = refused();
                loop.quit();
                return;
            }
            capSize(reply, request.maxBytes);
            auto complete = [&, reply, url] {
                out = finish(reply, request.maxBytes);
                out.finalUrl = url;
                reply->deleteLater();
                loop.quit();
            };
            if (reply->isFinished())
                complete();
            else
                QObject::connect(reply, &QNetworkReply::finished, &context, complete);
        });
        loop.exec();
        return out;
    }
    QNetworkReply *reply = start(&network, request);
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    loop.exec();
    const Reply out = finish(reply, request.maxBytes);
    delete reply;
    return out;
}

QString encode(const QString &value) { return QString::fromUtf8(QUrl::toPercentEncoding(value)); }

} // namespace Net
