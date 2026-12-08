#include "servers.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QUrlQuery>
#include <QUuid>
#include "player.h"
#include "sources.h"

namespace {
const char *ApiVersion = "1.16.1";
constexpr qint64 MaxAnswer = 16 << 20;
constexpr int MaxParts = 20000;

QString clean(const QString &text, int length = 300) {
    QString t = text.simplified();
    t.remove(QRegularExpression(QStringLiteral("[\\x00-\\x1f\\x7f]")));
    return t.left(length);
}

QString scheme(const QString &kind) {
    return kind == "subsonic" ? QStringLiteral("sub") : kind == "jellyfin" ? QStringLiteral("jf") : QStringLiteral("plex");
}

QString randomHex(int bytes) {
    QByteArray b(bytes, Qt::Uninitialized);
    for (char &c : b)
        c = char(QRandomGenerator::system()->bounded(256));
    return QString::fromLatin1(b.toHex());
}

// An id a server gave us, safe to put in a path or a URI.
bool plainId(const QString &id) {
    static const QRegularExpression shape(QStringLiteral("^[A-Za-z0-9_.-]{1,128}$"));
    return shape.match(id).hasMatch();
}
} // namespace

Servers::Servers(Sources *sources, Player *player, const QString &configDirectory, QObject *parent)
    : QObject(parent), m_sources(sources), m_player(player) {
    const QString config = configDirectory.isEmpty()
                               ? QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + "/cymtx"
                               : configDirectory;
    m_file = config + "/servers.json";
    load();
    m_plexPoll.setInterval(2000);
    if (!m_sources)
        return;
    for (const QString &kind : kinds()) {
        Sources::Provider p;
        p.resolve = [this, kind](const QString &uri, RelayTarget &target, bool &live, QString &error) {
            Server s;
            const QString item = uri.section(':', 2);
            if (!find(uri.section(':', 1, 1), s) || !plainId(item)) {
                error = tr("That server isn't set up in CymtX any more.");
                return false;
            }
            live = false;
            if (kind == "subsonic") {
                target.url = subsonicUrl(s, "stream", {{"id", item}, {"format", "raw"}});
            } else if (kind == "jellyfin") {
                target.url = QUrl(s.url + "/Audio/" + item + "/stream?static=true");
                target.headers = headers(s);
            } else {
                const QString part = m_plexParts.value(uri);
                if (part.isEmpty()) {
                    error = tr("Open the album on the server again to play this song.");
                    return false;
                }
                target.url = QUrl(s.url + part);
                target.headers = headers(s);
            }
            return true;
        };
        p.coverHeaders = [this](const QString &uri) {
            Server s;
            return find(uri.section(':', 1, 1), s) && s.kind != "subsonic" ? headers(s) : Net::Headers{};
        };
        if (kind == "subsonic")
            p.signCover = [this](const QUrl &cover) {
                for (const Server &s : std::as_const(m_servers))
                    if (s.kind == "subsonic" && cover.toString().startsWith(s.url + "/rest/")) {
                        QList<QPair<QString, QString>> query;
                        for (const auto &[k, v] : QUrlQuery(cover).queryItems(QUrl::FullyDecoded))
                            query.append({k, v});
                        return subsonicUrl(s, "getCoverArt", query);
                    }
                return cover;
            };
        m_sources->setProvider(scheme(kind), p);
    }
    connect(&m_plexPoll, &QTimer::timeout, this, [this] {
        if (++m_plexPolls > 150) {  // five minutes
            cancelPlex();
            fail(tr("Plex sign-in timed out. Try again."));
            return;
        }
        Net::Request r;
        r.url = QUrl(QString("https://plex.tv/api/v2/pins/%1").arg(m_plexPin));
        r.headers = {{"Accept", "application/json"}, {"X-Plex-Product", "CymtX"},
                     {"X-Plex-Client-Identifier", clientId().toUtf8()}};
        r.maxBytes = 64 * 1024;
        Net::fetch(r, this, [this](const Net::Reply &reply) {
            if (!reply.ok() || m_plexPin == 0)
                return;
            const QString token = QJsonDocument::fromJson(reply.body).object().value("authToken").toString();
            if (token.isEmpty())
                return;
            const QString address = m_plexAddress;
            cancelPlex();
            add("plex", address, {}, token);
        });
    });
}

Servers::~Servers() = default;

const QStringList &Servers::kinds() {
    static const QStringList list{"subsonic", "jellyfin", "plex"};
    return list;
}

QUrl Servers::normalise(const QString &address, const QString &kind) {
    QString a = address.trimmed();
    if (a.isEmpty())
        return {};
    if (!a.contains("://"))
        a = (a.startsWith("localhost") || a.startsWith("127.") || a.contains(QRegularExpression("^\\d+\\.\\d+\\.")) ||
             a.contains(':'))
                ? "http://" + a
                : "https://" + a;
    QUrl url(a);
    if (kind == "plex" && url.port() < 0 && url.scheme() == "http")
        url.setPort(32400);
    QString path = url.path();
    while (path.endsWith('/'))
        path.chop(1);
    url.setPath(path);
    url.setQuery(QString());
    url.setFragment(QString());
    return Net::allowedUrl(url) ? url : QUrl();
}

QString Servers::subsonicToken(const QString &password, const QString &salt) {
    return QString::fromLatin1(QCryptographicHash::hash((password + salt).toUtf8(), QCryptographicHash::Md5).toHex());
}

QString Servers::clientId() {
    if (m_clientId.isEmpty()) {
        m_clientId = QUuid::createUuid().toString(QUuid::WithoutBraces);
        save();
    }
    return m_clientId;
}

bool Servers::find(const QString &id, Server &out) const {
    for (const Server &s : m_servers)
        if (s.id == id) {
            out = s;
            return true;
        }
    return false;
}

QVariantList Servers::list() const {
    QVariantList out;
    for (const Server &s : m_servers)
        out << QVariantMap{{"id", s.id},
                           {"kind", s.kind},
                           {"name", s.name},
                           {"url", s.url},
                           {"user", s.user},
                           {"secure", s.url.startsWith("https://")}};
    return out;
}

void Servers::setCurrent(const QString &id) {
    if (id == m_current)
        return;
    m_current = id;
    m_albums.clear();
    m_songs.clear();
    m_album.clear();
    emit currentChanged();
    emit albumsChanged();
    emit songsChanged();
    if (!id.isEmpty())
        loadAlbums();
}

Net::Headers Servers::headers(const Server &s) const {
    const QByteArray client = m_clientId.toUtf8();
    const QByteArray version = QCoreApplication::applicationVersion().toUtf8();
    if (s.kind == "jellyfin") {
        QByteArray auth = "MediaBrowser Client=\"CymtX\", Device=\"Omarchy\", DeviceId=\"" + client + "\", Version=\"" +
                          (version.isEmpty() ? QByteArray("dev") : version) + "\"";
        if (!s.secret.isEmpty())
            auth += ", Token=\"" + s.secret.toUtf8() + "\"";
        return {{"Authorization", auth}, {"Accept", "application/json"}};
    }
    if (s.kind == "plex")
        return {{"X-Plex-Token", s.secret.toUtf8()},
                {"X-Plex-Client-Identifier", client},
                {"X-Plex-Product", "CymtX"},
                {"Accept", "application/json"}};
    return {};
}

QUrl Servers::subsonicUrl(const Server &s, const QString &endpoint, QList<QPair<QString, QString>> query) const {
    QUrl url(s.url + "/rest/" + endpoint + ".view");
    QUrlQuery q;
    for (const auto &[k, v] : query)
        if (k != "u" && k != "t" && k != "s" && k != "p" && k != "apiKey")
            q.addQueryItem(k, v);
    if (s.user.isEmpty()) {
        q.addQueryItem("apiKey", s.secret);  // OpenSubsonic API key
    } else {
        const QString salt = randomHex(6);
        q.addQueryItem("u", s.user);
        q.addQueryItem("t", subsonicToken(s.secret, salt));
        q.addQueryItem("s", salt);
    }
    q.addQueryItem("v", ApiVersion);
    q.addQueryItem("c", "CymtX");
    q.addQueryItem("f", "json");
    url.setQuery(q);
    return url;
}

void Servers::setBusy(int delta) {
    m_busy = std::max(0, m_busy + delta);
    emit busyChanged();
}

void Servers::fail(const QString &text) {
    m_error = text;
    emit busyChanged();
    emit message(text);
}

void Servers::call(const Server &s, const QString &path, const QList<QPair<QString, QString>> &query, Done done,
                   const QByteArray &method, const QByteArray &body) {
    Net::Request r;
    if (s.kind == "subsonic") {
        r.url = subsonicUrl(s, path, query);
    } else {
        QUrl url(s.url + path);
        QUrlQuery q;
        for (const auto &[k, v] : query)
            q.addQueryItem(k, v);
        url.setQuery(q);
        r.url = url;
        r.headers = headers(s);
    }
    r.method = method;
    r.body = body;
    if (!body.isEmpty())
        r.contentType = "application/json";
    r.maxBytes = MaxAnswer;
    r.timeoutMs = 20000;
    setBusy(1);
    Net::fetch(r, this, [this, done, kind = s.kind](const Net::Reply &reply) {
        // Busy until the answer is used: a call made from `done` (Plex's
        // libraries, then their albums) keeps it busy without a gap.
        struct Idle {
            Servers *servers;
            ~Idle() { servers->setBusy(-1); }
        } idle{this};
        if (!reply.ok()) {
            const QString why = reply.status == 401 || reply.status == 403 ? tr("The server refused the sign-in.") : reply.error;
            done({}, why);
            return;
        }
        const QJsonDocument doc = QJsonDocument::fromJson(reply.body);
        if (kind == "subsonic") {
            const QJsonObject r = doc.object().value("subsonic-response").toObject();
            if (r.value("status").toString() != "ok") {
                const QString message = clean(r.value("error").toObject().value("message").toString());
                done({}, message.isEmpty() ? tr("That isn't a Subsonic server.") : message);
                return;
            }
            done(QJsonDocument(r), {});
            return;
        }
        done(doc, {});
    });
}

QString Servers::coverUrl(const Server &s, const QString &id) const {
    if (id.isEmpty())
        return {};
    if (s.kind == "subsonic")
        return plainId(id) ? s.url + "/rest/getCoverArt.view?id=" + id + "&size=512" : QString();
    if (s.kind == "jellyfin")
        return plainId(id) ? s.url + "/Items/" + id + "/Images/Primary?maxWidth=512" : QString();
    // Plex: a path on the server.
    return id.startsWith("/library/") && !id.contains("..") ? s.url + id : QString();
}

QVariantMap Servers::albumMap(const Server &s, const QJsonObject &o) {
    QString id, title, artist, cover;
    int year = 0, count = 0;
    if (s.kind == "subsonic") {
        id = o.value("id").toString();
        title = o.value("name").toString(o.value("title").toString());
        artist = o.value("artist").toString();
        year = o.value("year").toInt();
        count = o.value("songCount").toInt();
        cover = o.value("coverArt").toString();
    } else if (s.kind == "jellyfin") {
        id = o.value("Id").toString();
        title = o.value("Name").toString();
        artist = o.value("AlbumArtist").toString(o.value("Artists").toArray().first().toString());
        year = o.value("ProductionYear").toInt();
        count = o.value("ChildCount").toInt();
        cover = o.value("ImageTags").toObject().contains("Primary") ? id : QString();
    } else {
        id = o.value("ratingKey").toString();
        title = o.value("title").toString();
        artist = o.value("parentTitle").toString();
        year = o.value("year").toInt();
        count = o.value("leafCount").toInt();
        cover = o.value("thumb").toString();
    }
    if (!plainId(id))
        return {};
    const QString url = coverUrl(s, cover);
    return {{"server", s.id},
            {"id", id},
            {"title", clean(title)},
            {"artist", clean(artist)},
            {"year", year},
            {"count", count},
            {"coverUrl", url},
            {"cover", m_sources && !url.isEmpty() ? m_sources->coverFor(scheme(s.kind) + ':' + s.id + ":album", url)
                                                  : QString()}};
}

QVariantMap Servers::songMap(const Server &s, const QJsonObject &o) {
    QString id, title, artist, album, cover;
    double duration = 0;
    int number = 0;
    if (s.kind == "subsonic") {
        id = o.value("id").toString();
        title = o.value("title").toString();
        artist = o.value("artist").toString();
        album = o.value("album").toString();
        duration = o.value("duration").toDouble();
        number = o.value("track").toInt();
        cover = o.value("coverArt").toString();
    } else if (s.kind == "jellyfin") {
        id = o.value("Id").toString();
        title = o.value("Name").toString();
        artist = o.value("Artists").toArray().first().toString(o.value("AlbumArtist").toString());
        album = o.value("Album").toString();
        duration = o.value("RunTimeTicks").toDouble() / 1e7;
        number = o.value("IndexNumber").toInt();
        cover = o.value("AlbumId").toString(id);
    } else {
        id = o.value("ratingKey").toString();
        title = o.value("title").toString();
        artist = o.value("originalTitle").toString(o.value("grandparentTitle").toString());
        album = o.value("parentTitle").toString();
        duration = o.value("duration").toDouble() / 1000;
        number = o.value("index").toInt();
        cover = o.value("parentThumb").toString(o.value("thumb").toString());
        const QString part = o.value("Media").toArray().first().toObject().value("Part").toArray().first().toObject()
                                 .value("key").toString();
        if (part.startsWith("/library/parts/") && !part.contains("..") && plainId(id)) {
            m_plexParts.insert("plex:" + s.id + ':' + id, part);
            if (m_plexParts.size() > MaxParts)
                m_plexParts.erase(m_plexParts.begin());
        }
    }
    if (!plainId(id))
        return {};
    const QString uri = scheme(s.kind) + ':' + s.id + ':' + id;
    const QString url = coverUrl(s, cover);
    return {{"uri", uri},
            {"title", clean(title).isEmpty() ? QStringLiteral("?") : clean(title)},
            {"artist", clean(artist)},
            {"album", clean(album)},
            {"duration", std::clamp(duration, 0.0, 48.0 * 3600)},
            {"number", number},
            {"coverUrl", url},
            {"cover", m_sources && !url.isEmpty() ? m_sources->coverFor(uri, url) : QString()}};
}

void Servers::add(const QString &kind, const QString &address, const QString &user, const QString &password) {
    m_error.clear();
    if (!kinds().contains(kind)) {
        fail(tr("CymtX doesn't know that kind of server."));
        return;
    }
    const QUrl url = normalise(address, kind);
    if (!url.isValid()) {
        fail(tr("That address doesn't look right. Try http://host:port."));
        return;
    }
    if (m_servers.size() >= MaxServers) {
        fail(tr("That's %1 servers already.").arg(MaxServers));
        return;
    }
    if (password.isEmpty()) {
        fail(kind == "plex" ? tr("Sign in with Plex first.") : tr("Enter the password."));
        return;
    }
    clientId();
    Server s;
    s.id = randomHex(3);
    s.kind = kind;
    s.url = url.toString();
    s.user = clean(user, 128);
    s.name = url.host();
    auto keep = [this](Server s, const QString &name) {
        if (!name.isEmpty())
            s.name = clean(name, 80);
        m_servers.append(s);
        save();
        emit listChanged();
        emit added(s.id);
        emit message(tr("Connected to %1.").arg(s.name));
        setCurrent(s.id);
    };
    if (kind == "subsonic") {
        s.secret = password;
        call(s, "ping", {}, [this, s, keep](const QJsonDocument &doc, const QString &error) {
            if (!error.isEmpty())
                return fail(tr("Couldn't sign in: %1").arg(error));
            const QJsonObject r = doc.object();
            const QString type = r.value("type").toString();
            keep(s, (type.isEmpty() ? QStringLiteral("Subsonic") : type.left(1).toUpper() + type.mid(1)) + " · " +
                        QUrl(s.url).host());
        });
    } else if (kind == "jellyfin") {
        const QByteArray body = QJsonDocument(QJsonObject{{"Username", s.user}, {"Pw", password}}).toJson(QJsonDocument::Compact);
        call(s, "/Users/AuthenticateByName", {},
             [this, s, keep](const QJsonDocument &doc, const QString &error) mutable {
                 const QJsonObject o = doc.object();
                 s.secret = o.value("AccessToken").toString();
                 s.userId = o.value("User").toObject().value("Id").toString();
                 if (!error.isEmpty() || s.secret.isEmpty() || !plainId(s.userId))
                     return fail(tr("Couldn't sign in: %1").arg(error.isEmpty() ? tr("no token came back") : error));
                 keep(s, "Jellyfin · " + QUrl(s.url).host());
             },
             "POST", body);
    } else {
        s.secret = password;  // the token from plex.tv
        call(s, "/library/sections", {}, [this, s, keep](const QJsonDocument &doc, const QString &error) {
            if (!error.isEmpty() || !doc.object().contains("MediaContainer"))
                return fail(tr("Couldn't reach Plex there: %1").arg(error.isEmpty() ? tr("not a Plex server") : error));
            keep(s, "Plex · " + QUrl(s.url).host());
        });
    }
}

void Servers::addPlex(const QString &address) {
    m_error.clear();
    if (!normalise(address, "plex").isValid()) {
        fail(tr("Enter your Plex server's address first, like http://192.168.1.10:32400."));
        return;
    }
    m_plexAddress = address;
    Net::Request r;
    r.url = QUrl("https://plex.tv/api/v2/pins?strong=true");
    r.method = "POST";
    r.headers = {{"Accept", "application/json"}, {"X-Plex-Product", "CymtX"},
                 {"X-Plex-Client-Identifier", clientId().toUtf8()}};
    r.maxBytes = 64 * 1024;
    setBusy(1);
    Net::fetch(r, this, [this](const Net::Reply &reply) {
        setBusy(-1);
        const QJsonObject o = QJsonDocument::fromJson(reply.body).object();
        const QString code = o.value("code").toString();
        m_plexPin = qint64(o.value("id").toDouble());
        if (!reply.ok() || code.isEmpty() || m_plexPin <= 0)
            return fail(tr("plex.tv didn't answer: %1").arg(reply.error));
        QUrlQuery q;
        q.addQueryItem("clientID", clientId());
        q.addQueryItem("code", code);
        q.addQueryItem("context[device][product]", "CymtX");
        m_plexLink = "https://app.plex.tv/auth#?" + q.toString(QUrl::FullyEncoded);
        m_plexPolls = 0;
        m_plexPoll.start();
        emit plexChanged();
    });
}

void Servers::cancelPlex() {
    m_plexPoll.stop();
    m_plexPin = 0;
    m_plexLink.clear();
    emit plexChanged();
}

void Servers::remove(const QString &id) {
    for (int i = 0; i < m_servers.size(); ++i)
        if (m_servers[i].id == id) {
            m_servers.removeAt(i);
            save();
            emit listChanged();
            if (m_current == id)
                setCurrent(m_servers.isEmpty() ? QString() : m_servers.first().id);
            return;
        }
}

void Servers::loadAlbums(const QString &sort, int offset) {
    Server s;
    if (!find(m_current, s))
        return;
    const int generation = ++m_generation;
    const bool byName = sort == "name";
    auto adopt = [this, generation, offset](const QVariantList &found) {
        if (generation != m_generation)
            return;
        if (offset == 0)
            m_albums.clear();
        m_albums += found;
        m_songs.clear();
        m_album.clear();
        emit albumsChanged();
        emit songsChanged();
    };
    auto parse = [this, s](const QJsonArray &items) {
        QVariantList out;
        for (const QJsonValue &v : items) {
            const QVariantMap a = albumMap(s, v.toObject());
            if (!a.isEmpty())
                out << a;
        }
        return out;
    };
    auto failed = [this](const QString &error) { fail(tr("The server didn't answer: %1").arg(error)); };
    if (s.kind == "subsonic") {
        call(s, "getAlbumList2",
             {{"type", byName ? "alphabeticalByName" : "newest"}, {"size", QString::number(PageSize)},
              {"offset", QString::number(offset)}},
             [=](const QJsonDocument &doc, const QString &error) {
                 if (!error.isEmpty())
                     return failed(error);
                 adopt(parse(doc.object().value("albumList2").toObject().value("album").toArray()));
             });
    } else if (s.kind == "jellyfin") {
        call(s, "/Users/" + s.userId + "/Items",
             {{"IncludeItemTypes", "MusicAlbum"}, {"Recursive", "true"},
              {"SortBy", byName ? "SortName" : "DateCreated,SortName"}, {"SortOrder", byName ? "Ascending" : "Descending"},
              {"Limit", QString::number(PageSize)}, {"StartIndex", QString::number(offset)},
              {"Fields", "ChildCount,ProductionYear"}},
             [=](const QJsonDocument &doc, const QString &error) {
                 if (!error.isEmpty())
                     return failed(error);
                 adopt(parse(doc.object().value("Items").toArray()));
             });
    } else {
        call(s, "/library/sections", {}, [=](const QJsonDocument &doc, const QString &error) {
            if (!error.isEmpty())
                return failed(error);
            for (const QJsonValue &v : doc.object().value("MediaContainer").toObject().value("Directory").toArray()) {
                const QJsonObject d = v.toObject();
                if (d.value("type").toString() != "artist" || !plainId(d.value("key").toString()))
                    continue;
                call(s, "/library/sections/" + d.value("key").toString() + "/all",
                     {{"type", "9"}, {"sort", byName ? "titleSort" : "addedAt:desc"},
                      {"X-Plex-Container-Start", QString::number(offset)},
                      {"X-Plex-Container-Size", QString::number(PageSize)}},
                     [=](const QJsonDocument &albums, const QString &error) {
                         if (!error.isEmpty())
                             return failed(error);
                         adopt(parse(albums.object().value("MediaContainer").toObject().value("Metadata").toArray()));
                     });
                break;  // the first music library
            }
        });
    }
}

void Servers::openAlbumThen(const QString &albumId, std::function<void(const QVariantList &)> then) {
    Server s;
    if (!find(m_current, s) || !plainId(albumId))
        return;
    auto parse = [this, s, then](const QJsonArray &items) {
        QVariantList out;
        for (const QJsonValue &v : items) {
            const QVariantMap song = songMap(s, v.toObject());
            if (!song.isEmpty())
                out << song;
        }
        then(out);
    };
    auto failed = [this](const QString &error) { fail(tr("The server didn't answer: %1").arg(error)); };
    if (s.kind == "subsonic")
        call(s, "getAlbum", {{"id", albumId}}, [=](const QJsonDocument &doc, const QString &error) {
            if (!error.isEmpty())
                return failed(error);
            parse(doc.object().value("album").toObject().value("song").toArray());
        });
    else if (s.kind == "jellyfin")
        call(s, "/Users/" + s.userId + "/Items",
             {{"ParentId", albumId}, {"IncludeItemTypes", "Audio"}, {"Recursive", "true"},
              {"SortBy", "ParentIndexNumber,IndexNumber,SortName"}},
             [=](const QJsonDocument &doc, const QString &error) {
                 if (!error.isEmpty())
                     return failed(error);
                 parse(doc.object().value("Items").toArray());
             });
    else
        call(s, "/library/metadata/" + albumId + "/children", {}, [=](const QJsonDocument &doc, const QString &error) {
            if (!error.isEmpty())
                return failed(error);
            parse(doc.object().value("MediaContainer").toObject().value("Metadata").toArray());
        });
}

void Servers::openAlbum(const QString &albumId) {
    QVariantMap info;
    for (const QVariant &v : std::as_const(m_albums))
        if (v.toMap().value("id").toString() == albumId)
            info = v.toMap();
    const int generation = ++m_generation;
    openAlbumThen(albumId, [this, info, generation](const QVariantList &songs) {
        if (generation != m_generation)
            return;
        m_album = info;
        m_songs = songs;
        emit songsChanged();
    });
}

void Servers::search(const QString &text) {
    Server s;
    const QString q = clean(text, 120);
    if (!find(m_current, s))
        return;
    if (q.isEmpty()) {
        loadAlbums();
        return;
    }
    const int generation = ++m_generation;
    auto adopt = [this, generation](const QVariantList &albums, const QVariantList &songs) {
        if (generation != m_generation)
            return;
        m_albums = albums;
        m_songs = songs;
        m_album.clear();
        emit albumsChanged();
        emit songsChanged();
    };
    auto failed = [this](const QString &error) { fail(tr("The server didn't answer: %1").arg(error)); };
    if (s.kind == "subsonic") {
        call(s, "search3", {{"query", q}, {"albumCount", "30"}, {"songCount", "60"}, {"artistCount", "0"}},
             [=](const QJsonDocument &doc, const QString &error) {
                 if (!error.isEmpty())
                     return failed(error);
                 const QJsonObject r = doc.object().value("searchResult3").toObject();
                 QVariantList albums, songs;
                 for (const QJsonValue &v : r.value("album").toArray())
                     if (const QVariantMap a = albumMap(s, v.toObject()); !a.isEmpty())
                         albums << a;
                 for (const QJsonValue &v : r.value("song").toArray())
                     if (const QVariantMap x = songMap(s, v.toObject()); !x.isEmpty())
                         songs << x;
                 adopt(albums, songs);
             });
    } else if (s.kind == "jellyfin") {
        call(s, "/Users/" + s.userId + "/Items",
             {{"searchTerm", q}, {"IncludeItemTypes", "MusicAlbum,Audio"}, {"Recursive", "true"}, {"Limit", "90"},
              {"Fields", "ChildCount,ProductionYear"}},
             [=](const QJsonDocument &doc, const QString &error) {
                 if (!error.isEmpty())
                     return failed(error);
                 QVariantList albums, songs;
                 for (const QJsonValue &v : doc.object().value("Items").toArray()) {
                     const QJsonObject o = v.toObject();
                     if (o.value("Type").toString() == "MusicAlbum") {
                         if (const QVariantMap a = albumMap(s, o); !a.isEmpty())
                             albums << a;
                     } else if (const QVariantMap x = songMap(s, o); !x.isEmpty()) {
                         songs << x;
                     }
                 }
                 adopt(albums, songs);
             });
    } else {
        call(s, "/hubs/search", {{"query", q}, {"limit", "40"}}, [=](const QJsonDocument &doc, const QString &error) {
            if (!error.isEmpty())
                return failed(error);
            QVariantList albums, songs;
            for (const QJsonValue &h : doc.object().value("MediaContainer").toObject().value("Hub").toArray()) {
                const QString type = h.toObject().value("type").toString();
                for (const QJsonValue &v : h.toObject().value("Metadata").toArray()) {
                    if (type == "album") {
                        if (const QVariantMap a = albumMap(s, v.toObject()); !a.isEmpty())
                            albums << a;
                    } else if (type == "track") {
                        if (const QVariantMap x = songMap(s, v.toObject()); !x.isEmpty())
                            songs << x;
                    }
                }
            }
            adopt(albums, songs);
        });
    }
}

void Servers::playAlbum(const QString &albumId, bool shuffle) {
    openAlbumThen(albumId, [this, shuffle](const QVariantList &songs) {
        if (m_player)
            m_player->setShuffle(shuffle);
        playSongs(songs, shuffle && !songs.isEmpty() ? int(QRandomGenerator::global()->bounded(songs.size())) : 0);
    });
}

namespace {
QStringList remembered(Sources *sources, const QVariantList &songs) {
    QStringList uris;
    for (const QVariant &v : songs) {
        const QVariantMap s = v.toMap();
        const QString uri = s.value("uri").toString();
        if (!Sources::isRemote(uri))
            continue;
        if (sources) {
            Track t;
            t.title = s.value("title").toString();
            t.artist = s.value("artist").toString();
            t.album = s.value("album").toString();
            t.duration = s.value("duration").toDouble();
            t.number = s.value("number").toInt();
            sources->remember(uri, t, s.value("coverUrl").toString());
        }
        uris << uri;
    }
    return uris;
}
} // namespace

void Servers::playSongs(const QVariantList &songs, int start) {
    const QStringList uris = remembered(m_sources, songs);
    if (m_player && !uris.isEmpty())
        m_player->playPaths(uris, std::clamp(start, 0, int(uris.size()) - 1));
    save();  // Plex songs' file paths, for the restored queue
}

void Servers::enqueueSongs(const QVariantList &songs) {
    const QStringList uris = remembered(m_sources, songs);
    if (m_player && !uris.isEmpty())
        m_player->enqueue(uris);
    save();
}

QJsonObject Servers::command(const QStringList &args, const QString &stdinPassword) {
    const QString what = args.value(0);
    auto pick = [this](const QString &n) -> QString {
        bool ok = false;
        const int i = n.toInt(&ok);
        if (ok)
            return i >= 1 && i <= m_servers.size() ? m_servers[i - 1].id : QString();
        for (const Server &s : std::as_const(m_servers))
            if (s.id == n || s.name.contains(n, Qt::CaseInsensitive))
                return s.id;
        return {};
    };
    if (what == "list" || what.isEmpty()) {
        QJsonArray lines;
        int i = 0;
        for (const Server &s : std::as_const(m_servers))
            lines.append(QString("%1. %2  %3%4%5").arg(++i).arg(s.name, s.url)
                             .arg(s.user.isEmpty() ? QString() : "  as " + s.user)
                             .arg(s.url.startsWith("http://") ? "  (not encrypted)" : ""));
        if (lines.isEmpty())
            lines.append(QString("No servers yet. Add one with: cymtx server add <navidrome|subsonic|jellyfin|plex> <address> [user]"));
        return {{"ok", true}, {"servers", QJsonArray::fromVariantList(list())}, {"lines", lines}};
    }
    if (what == "add" && args.size() >= 3) {
        QString kind = args[1].toLower();
        if (kind == "navidrome" || kind == "gonic" || kind == "airsonic" || kind == "opensubsonic")
            kind = "subsonic";
        if (kind == "plex")
            return {{"ok", false}, {"error", "Plex signs in through plex.tv: use the Servers page, or pass a token with --token-stdin"}};
        if (stdinPassword.isEmpty())
            return {{"ok", false}, {"error", "give the password on standard input: echo 'secret' | cymtx server add ... --password-stdin"}};
        add(kind, args[2], args.value(3), stdinPassword);
        return {{"ok", true}, {"lines", QJsonArray{"Checking the sign-in; see it with: cymtx server list"}}};
    }
    if (what == "add-plex-token" && args.size() >= 2) {
        if (stdinPassword.isEmpty())
            return {{"ok", false}, {"error", "give the token on standard input"}};
        add("plex", args[1], {}, stdinPassword);
        return {{"ok", true}, {"lines", QJsonArray{"Checking the token; see it with: cymtx server list"}}};
    }
    if (what == "remove" && args.size() >= 2) {
        const QString id = pick(args.mid(1).join(' '));
        if (id.isEmpty())
            return {{"ok", false}, {"error", "no such server"}};
        remove(id);
        return {{"ok", true}, {"lines", QJsonArray{"Removed."}}};
    }
    if (what == "play" && args.size() >= 3) {
        const QString id = pick(args[1]);
        if (id.isEmpty() || !plainId(args[2]))
            return {{"ok", false}, {"error", "play takes: <server> <album id>"}};
        setCurrent(id);
        playAlbum(args[2], args.value(3) == "shuffle");
        return {{"ok", true}, {"lines", QJsonArray{"Playing the album."}}};
    }
    return {{"ok", false}, {"error", "server takes: list, add <kind> <address> [user] --password-stdin, remove <server>, "
                                     "albums <server> [words], play <server> <album id> [shuffle]"}};
}

void Servers::save() {
    QJsonArray servers;
    for (const Server &s : std::as_const(m_servers))
        servers.append(QJsonObject{{"id", s.id},     {"kind", s.kind}, {"name", s.name}, {"url", s.url},
                                   {"user", s.user}, {"secret", s.secret}, {"userId", s.userId}});
    QJsonObject parts;
    for (auto it = m_plexParts.cbegin(); it != m_plexParts.cend(); ++it)
        parts.insert(it.key(), it.value());
    QDir().mkpath(QFileInfo(m_file).absolutePath());
    QFile::setPermissions(QFileInfo(m_file).absolutePath(), QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    QSaveFile out(m_file);
    if (!out.open(QIODevice::WriteOnly))
        return;
    // Only you can read it: it holds passwords and tokens.
    out.setPermissions(QFile::ReadOwner | QFile::WriteOwner);
    out.write(QJsonDocument(QJsonObject{{"version", 1}, {"client", m_clientId}, {"servers", servers}, {"plexParts", parts}})
                  .toJson(QJsonDocument::Compact));
    out.commit();
}

void Servers::load() {
    QFile in(m_file);
    if (!in.open(QIODevice::ReadOnly) || in.size() > 8 << 20)
        return;
    const QJsonObject root = QJsonDocument::fromJson(in.readAll()).object();
    m_clientId = root.value("client").toString().left(64);
    for (const QJsonValue &v : root.value("servers").toArray()) {
        const QJsonObject o = v.toObject();
        Server s;
        s.id = o.value("id").toString();
        s.kind = o.value("kind").toString();
        s.url = normalise(o.value("url").toString(), s.kind).toString();
        if (!plainId(s.id) || !kinds().contains(s.kind) || s.url.isEmpty())
            continue;
        s.name = clean(o.value("name").toString(), 80);
        s.user = clean(o.value("user").toString(), 128);
        s.secret = o.value("secret").toString();
        s.userId = o.value("userId").toString();
        m_servers.append(s);
        if (m_servers.size() == MaxServers)
            break;
    }
    const QJsonObject parts = root.value("plexParts").toObject();
    for (auto it = parts.begin(); it != parts.end() && m_plexParts.size() < MaxParts; ++it)
        if (it.key().startsWith("plex:") && it.value().toString().startsWith("/library/parts/"))
            m_plexParts.insert(it.key(), it.value().toString());
    if (!m_servers.isEmpty())
        m_current = m_servers.first().id;
}
