#include "phoneremote.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QCryptographicHash>
#include <QFutureWatcher>
#include <QJsonArray>
#include <QtConcurrent>
#include <QJsonDocument>
#include <QPointer>
#include <QProcess>
#include <QRandomGenerator>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTcpSocket>
#include <QTimer>
#include <QUrl>
#include "audiooutput.h"
#include "library.h"
#include "playlists.h"
#include "podcasts.h"
#include "radio.h"
#include "recap.h"
#include "theme.h"
#include "player.h"
#include "safety.h"
#include "phoneaudio.h"
#include "visual.h"

namespace {
constexpr int MaxHeader = 8192;
constexpr int MaxBody = 65536;
constexpr qint64 PhoneAudioBacklog = 256 * 1000 / 8 * 10;  // ten seconds at 256 kbit/s

// The app's files, built into CymtX (src/phone/): nothing is fetched
// from anywhere else, and the page's CSP says so.
struct Asset {
    const char *name, *file, *type;
};
constexpr Asset Assets[] = {
    {"", ":/phone/index.html", "text/html; charset=utf-8"},
    {"index.html", ":/phone/index.html", "text/html; charset=utf-8"},
    {"app.js", ":/phone/app.js", "text/javascript; charset=utf-8"},
    {"visual.js", ":/phone/visual.js", "text/javascript; charset=utf-8"},
    {"look.js", ":/phone/look.js", "text/javascript; charset=utf-8"},
    {"app.css", ":/phone/app.css", "text/css; charset=utf-8"},
    {"manifest.webmanifest", ":/phone/manifest.webmanifest", "application/manifest+json"},
    {"icon-180.png", ":/phone/icon-180.png", "image/png"},
    {"icon-512.png", ":/phone/icon-512.png", "image/png"},
};

// What of the player's status goes to the phone: by name, so nothing new
// (a path, say) leaks out because the status grew.
const char *StatusKeys[] = {"playing", "title",  "artist", "album",  "position", "duration", "volume", "index",
                            "queue",   "blend",  "drift",  "shuffle", "repeat",  "normalize", "mono",  "speed",
                            "live",    "sleep",  "following", "problem", "library"};

QString randomToken() {
    QByteArray b(24, Qt::Uninitialized);
    for (char &c : b)
        c = char(QRandomGenerator::system()->bounded(256));
    return QString::fromLatin1(b.toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals));
}

bool sameText(const QString &a, const QString &b) {
    // Constant time over the longer one: no early exit on a wrong guess.
    const QByteArray x = a.toUtf8(), y = b.toUtf8();
    int diff = int(x.size() ^ y.size());
    for (int i = 0; i < std::max(x.size(), y.size()); ++i)
        diff |= (i < x.size() ? x[i] : 0) ^ (i < y.size() ? y[i] : 0);
    return diff == 0;
}
} // namespace

PhoneRemote::PhoneRemote(Player *player, const QString &configDirectory, QObject *parent)
    : QObject(parent), m_player(player) {
    const QString config = configDirectory.isEmpty()
                               ? QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + "/cymtx"
                               : configDirectory;
    m_file = config + "/phone.json";
    m_clock.start();
    // Comments down the visual streams while the music is paused (no frames
    // then), so nothing between here and the phone closes them as idle.
    m_keepAlive.setInterval(10000);
    connect(&m_keepAlive, &QTimer::timeout, this, [this] {
        for (const Watcher &w : std::as_const(m_watchers))
            w.socket->write(":\n\n");
    });
    load();
    connect(&m_server, &QTcpServer::newConnection, this, [this] {
        while (QTcpSocket *s = m_server.nextPendingConnection())
            serve(s, false);
    });
    connect(&m_tailnet, &QTcpServer::newConnection, this, [this] {
        while (QTcpSocket *s = m_tailnet.nextPendingConnection())
            serve(s, true);
    });
    if (m_enabled) {
        m_enabled = false;
        setEnabled(true);
    }
}

PhoneRemote::~PhoneRemote() = default;

QString PhoneRemote::link() const {
    return m_server.isListening() ? QString("http://127.0.0.1:%1/%2/").arg(m_server.serverPort()).arg(m_token) : QString();
}

void PhoneRemote::setEnabled(bool on) {
    if (on == m_enabled)
        return;
    m_error.clear();
    if (on) {
        if (m_token.isEmpty())
            m_token = randomToken();
        // The same port each time, so a shared address keeps working.
        if (!m_server.listen(QHostAddress::LocalHost, m_savedPort) && !m_server.listen(QHostAddress::LocalHost, 0)) {
            m_error = tr("CymtX couldn't open the phone remote: %1").arg(m_server.errorString());
            emit changed();
            return;
        }
        m_savedPort = m_server.serverPort();
        readTailscale();
    } else {
        m_server.close();
        m_tailnet.close();
        for (QTcpSocket *s : QList<QTcpSocket *>(m_listeners))
            s->abort();
        for (const Watcher &w : QList<Watcher>(m_watchers))
            w.socket->abort();
        if (m_shared)
            unshare();
    }
    m_enabled = on;
    if (m_audio)
        m_audio->setPhoneAvailable(on);
    save();
    emit changed();
    // Still shared from last time: tailscale serve must reach the tailnet
    // listener on its old port. If that port is gone, or an older CymtX
    // pointed serve at the local one, point it again.
    if (on && m_shared) {
        const quint16 before = m_savedTailnetPort;
        if (!openTailnet() || m_tailnet.serverPort() != before)
            share();
    }
}

bool PhoneRemote::openTailnet() {
    if (!m_tailnet.isListening() && !m_tailnet.listen(QHostAddress::LocalHost, m_savedTailnetPort) &&
        !m_tailnet.listen(QHostAddress::LocalHost, 0))
        return false;
    m_savedTailnetPort = m_tailnet.serverPort();
    return true;
}

QString PhoneRemote::splitPath(const QString &path, QString &rest) {
    QString p = QUrl(path).path();
    if (p.startsWith("/cymtx/"))
        p = p.mid(6);  // when tailscale serve keeps its mount path
    if (!p.startsWith('/'))
        return {};
    const int slash = p.indexOf('/', 1);
    const QString token = p.mid(1, slash < 0 ? -1 : slash - 1);
    rest = slash < 0 ? QString() : p.mid(slash + 1);
    return token;
}

void PhoneRemote::answer(QTcpSocket *socket, int status, const QByteArray &type, const QByteArray &body) {
    const QByteArray reason = status == 200 ? "OK" : status == 403 ? "Forbidden" : status == 404 ? "Not Found"
                              : status == 405 ? "Method Not Allowed" : status == 413 ? "Payload Too Large" : "Bad Request";
    QByteArray head = "HTTP/1.1 " + QByteArray::number(status) + ' ' + reason + "\r\nContent-Type: " + type +
                      "\r\nContent-Length: " + QByteArray::number(body.size()) +
                      "\r\nCache-Control: no-store\r\nX-Content-Type-Options: nosniff\r\nReferrer-Policy: no-referrer\r\n"
                      "Content-Security-Policy: default-src 'self'; img-src 'self'; script-src 'self'; "
                      "style-src 'self'; connect-src 'self'; media-src 'self'; manifest-src 'self'; frame-ancestors 'none'; base-uri 'none'\r\n"
                      "Connection: close\r\n\r\n";
    socket->write(head + body);
    socket->disconnectFromHost();
}

void PhoneRemote::serve(QTcpSocket *socket, bool tailnet) {
    connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
    QTimer::singleShot(10000, socket, [socket] {
        if (!socket->property("listening").toBool())
            socket->abort();
    });
    connect(socket, &QTcpSocket::readyRead, this, [this, socket, tailnet] {
        if (socket->property("done").toBool())
            return;
        QByteArray buffer = socket->property("buffer").toByteArray() + socket->readAll();
        const int end = buffer.indexOf("\r\n\r\n");
        if (end < 0) {
            if (buffer.size() > MaxHeader)
                return answer(socket, 400, "text/plain", "too long\n");
            socket->setProperty("buffer", buffer);
            return;
        }
        const QList<QByteArray> lines = buffer.left(end).split('\n');
        const QList<QByteArray> request = lines.value(0).trimmed().split(' ');
        int length = 0;
        QString login;
        for (const QByteArray &line : lines.mid(1)) {
            const int colon = line.indexOf(':');
            if (colon <= 0)
                continue;
            const QByteArray name = line.left(colon).trimmed().toLower();
            const QByteArray value = line.mid(colon + 1).trimmed();
            if (name == "content-length")
                length = value.toInt();
            else if (name == "tailscale-user-login")
                login = QString::fromUtf8(value);
        }
        if (length < 0 || length > MaxBody)
            return answer(socket, 413, "text/plain", "too long\n");
        const QByteArray body = buffer.mid(end + 4);
        if (body.size() < length) {
            socket->setProperty("buffer", buffer);
            return;
        }
        socket->setProperty("done", true);
        const QString method = QString::fromLatin1(request.value(0));
        QString rest;
        const QString token = splitPath(QString::fromLatin1(request.value(1)), rest);
        // Lock one: the token. Lock two: on the tailnet, it must be you; the
        // tailnet listener takes no login as not you.
        if (m_token.isEmpty() || !sameText(token, m_token))
            return answer(socket, 404, "text/plain", "not found\n");
        if ((tailnet || !login.isEmpty()) &&
            (login.isEmpty() || m_owner.isEmpty() || login.compare(m_owner, Qt::CaseInsensitive) != 0))
            return answer(socket, 403, "text/plain", "not yours\n");
        if (method == "GET")
            for (const Asset &a : Assets)
                if (rest == QLatin1String(a.name)) {
                    QFile f(QString::fromLatin1(a.file));
                    if (!f.open(QIODevice::ReadOnly))
                        return answer(socket, 500, "text/plain", "asset missing\n");
                    return answer(socket, 200, a.type, f.readAll());
                }
        const QUrlQuery query(QUrl(QString::fromLatin1(request.value(1))).query());
        if (method == "GET" && rest == "listen.mp3" && m_audio)
            return listen(socket, query.queryItemValue("n"));
        if (method == "GET" && rest == "api/visual" && m_spectrum)
            return watch(socket, query);
        if (method == "GET" && rest == "api/cover") {
            const QString id = query.hasQueryItem("id") ? query.queryItemValue("id", QUrl::FullyDecoded)
                                                        : (m_player ? m_player->shownAlbumId() : QString());
            return cover(socket, id, query.queryItemValue("size") == "256" ? 256 : 512);
        }
        int status = 200;
        const QJsonObject reply = handle(method, rest, query, body.left(length), status);
        answer(socket, status, "application/json", QJsonDocument(reply).toJson(QJsonDocument::Compact));
    });
}

QString PhoneRemote::trackId(const QString &path) {
    return QString::fromLatin1(QCryptographicHash::hash(path.toUtf8(), QCryptographicHash::Sha1)
                                   .toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals)
                                   .left(16));
}

QJsonObject PhoneRemote::trackJson(const QString &path) const {
    const Track t = m_player->library()->describe(path);
    return {{"id", trackId(path)}, {"title", t.title},     {"artist", t.artist},     {"album", t.album},
            {"cover", t.albumId},  {"number", t.number},   {"disc", t.disc},         {"duration", t.duration}};
}

QStringList PhoneRemote::pathsFor(const QJsonValue &ids) {
    const Library *library = m_player->library();
    if (m_ids.size() != int(library->tracks().size())) {
        m_ids.clear();
        for (const Track &t : library->tracks())
            m_ids.insert(trackId(t.path), t.path);
    }
    QStringList out;
    for (const QJsonValue &v : ids.toArray()) {
        const QString path = m_ids.value(v.toString());
        if (!path.isEmpty())
            out << path;
        if (out.size() >= 5000)
            break;
    }
    return out;
}

QVariantMap PhoneRemote::station(const QString &uuid) const {
    if (!m_radio || uuid.isEmpty())
        return {};
    for (const QVariantList &list : {m_radio->favourites(), m_radio->recent(), m_radio->stations()})
        for (const QVariant &v : list)
            if (v.toMap().value("uuid").toString() == uuid)
                return v.toMap();
    return {};
}

void PhoneRemote::cover(QTcpSocket *socket, const QString &id, int size) {
    if (id.isEmpty() || id.size() > 64)
        return answer(socket, 404, "text/plain", "no cover\n");
    // Making a cover can read a file or fetch one: off the GUI thread.
    auto *watcher = new QFutureWatcher<QByteArray>(socket);
    connect(watcher, &QFutureWatcherBase::finished, socket, [this, socket, watcher] {
        const QByteArray jpeg = watcher->result();
        watcher->deleteLater();
        if (jpeg.isEmpty())
            return answer(socket, 404, "text/plain", "no cover\n");
        answer(socket, 200, "image/jpeg", jpeg);
    });
    watcher->setFuture(QtConcurrent::run([id, size] {
        const QString file = Covers::ensure(id, size);
        QFile f(file);
        return !file.isEmpty() && f.open(QIODevice::ReadOnly) ? f.read(4 << 20) : QByteArray();
    }));
}

QJsonObject PhoneRemote::handle(const QString &method, const QString &rest, const QUrlQuery &query,
                                const QByteArray &body, int &status) {
    if (!m_player) {
        status = 404;
        return {};
    }
    Library *library = m_player->library();
    const QString arg = query.queryItemValue("q", QUrl::FullyDecoded).left(200);
    const QString id = query.queryItemValue("id", QUrl::FullyDecoded).left(200);

    if (method == "GET") {
        if (rest == "api/status") {
            QJsonArray queue;
            if (!m_player->following()) {
                const QStringList &paths = m_player->queuePaths();
                const int from = std::max(0, m_player->currentIndex() - 5);
                for (int i = from; i < paths.size() && i < from + 40; ++i) {
                    const Track t = library->describe(paths[i]);
                    queue.append(QJsonObject{{"index", i}, {"title", t.title}, {"artist", t.artist},
                                             {"current", i == m_player->currentIndex()}});
                }
            }
            const QJsonObject full = m_player->status();
            QJsonObject s;
            for (const char *key : StatusKeys)
                if (full.contains(QLatin1String(key)))
                    s.insert(QLatin1String(key), full.value(QLatin1String(key)));
            s.insert("output", m_audio && m_audio->onPhone() ? "phone" : "computer");
            s.insert("canPlayHere", m_audio != nullptr);
            s.insert("cover", m_player->shownAlbumId());
            s.insert("eqPreset", m_player->eqPreset());
            s.insert("eqPresets", QJsonArray::fromStringList(m_player->eqPresets()));
            s.insert("eq", m_player->eqEnabled());
            if (m_theme) {
                s.insert("accent", m_theme->accent());
                s.insert("palette", QJsonArray::fromStringList(m_theme->palette()));
                s.insert("theme", m_theme->look());
            }
            s.insert("calm", m_player->calm());
            return {{"status", s}, {"queue", queue}};
        }
        if (rest == "api/queue") {
            QJsonArray out;
            if (!m_player->following()) {
                const QStringList &paths = m_player->queuePaths();
                for (int i = 0; i < paths.size() && i < 3000; ++i) {
                    QJsonObject t = trackJson(paths[i]);
                    t.insert("index", i);
                    t.insert("current", i == m_player->currentIndex());
                    out.append(t);
                }
            }
            return {{"queue", out}, {"index", m_player->currentIndex()}};
        }
        if (rest == "api/albums") {
            QJsonArray out;
            for (const Album &a : library->albums())
                out.append(QJsonObject{{"id", a.id}, {"title", a.title}, {"artist", a.artist}, {"year", a.year},
                                       {"count", int(a.tracks.size())}, {"added", a.added}});
            return {{"albums", out}};
        }
        if (rest == "api/album") {
            const Album *a = library->album(id);
            if (!a) {
                status = 404;
                return {};
            }
            QJsonArray tracks;
            for (const QString &path : library->albumPaths(a->id))
                tracks.append(trackJson(path));
            return {{"album", QJsonObject{{"id", a->id}, {"title", a->title}, {"artist", a->artist}, {"year", a->year},
                                          {"duration", a->duration}}},
                    {"tracks", tracks}};
        }
        if (rest == "api/search") {
            QJsonArray out;
            const QStringList words = arg.toLower().split(' ', Qt::SkipEmptyParts);
            if (!words.isEmpty())
                for (const Track &t : library->tracks()) {
                    bool all = true;
                    for (const QString &w : words)
                        all = all && t.search.contains(w);
                    if (all)
                        out.append(trackJson(t.path));
                    if (out.size() >= 200)
                        break;
                }
            return {{"tracks", out}};
        }
        if (rest == "api/playlists") {
            QJsonArray out;
            if (m_playlists)
                for (const QVariant &v : m_playlists->all()) {
                    const QVariantMap p = v.toMap();
                    out.append(QJsonObject{{"id", p.value("id").toString()}, {"name", p.value("name").toString()},
                                           {"smart", p.value("smart").toBool()}, {"pinned", p.value("pinned").toBool()},
                                           {"count", p.value("count").toInt()}});
                }
            return {{"playlists", out}};
        }
        if (rest == "api/playlist" && m_playlists) {
            QJsonArray tracks;
            const QStringList paths = m_playlists->paths(id);
            for (int i = 0; i < paths.size() && i < 3000; ++i)
                tracks.append(trackJson(paths[i]));
            return {{"tracks", tracks}};
        }
        if (rest == "api/radio" && m_radio) {
            QSet<QString> starred;
            for (const QVariant &v : m_radio->favourites())
                starred << v.toMap().value("uuid").toString();
            auto stations = [&starred](const QVariantList &list) {
                QJsonArray out;
                for (int i = 0; i < list.size() && i < 300; ++i) {
                    const QVariantMap m = list[i].toMap();
                    const QString uuid = m.value("uuid").toString();
                    out.append(QJsonObject{{"uuid", uuid}, {"name", m.value("name").toString()},
                                           {"country", m.value("country").toString()},
                                           {"tags", QJsonArray::fromStringList(m.value("tags").toStringList().mid(0, 4))},
                                           {"codec", m.value("codec").toString()},
                                           {"bitrate", m.value("bitrate").toInt()},
                                           {"favourite", starred.contains(uuid)}});
                }
                return out;
            };
            return {{"favourites", stations(m_radio->favourites())}, {"recent", stations(m_radio->recent())},
                    {"stations", stations(m_radio->stations())}, {"busy", m_radio->busy()},
                    {"error", m_radio->error()}, {"query", m_radio->query()},
                    {"traveling", m_radio->traveling()}, {"place", m_radio->travelPlace()},
                    {"minutes", m_radio->travelMinutes()}};
        }
        if (rest == "api/recap" && m_recap) {
            const QString kind = query.queryItemValue("kind");
            QJsonObject r = m_recap->json(QStringList{"month", "quarter", "year", "all"}.contains(kind) ? kind : "month",
                                          query.queryItemValue("key").left(16));
            r.remove("songPaths");  // files stay on the computer
            return r;
        }
        if (rest == "api/themes" && m_theme)
            return {{"themes", m_theme->installed()}, {"current", m_theme->look().value("name")}};
        if (rest == "api/podcasts" && m_podcasts) {
            auto pick = [](const QVariantList &list, std::initializer_list<const char *> keys, int cap) {
                QJsonArray out;
                for (int i = 0; i < list.size() && i < cap; ++i) {
                    const QVariantMap m = list[i].toMap();
                    QJsonObject o;
                    for (const char *k : keys)
                        o.insert(QLatin1String(k), QJsonValue::fromVariant(m.value(QLatin1String(k))));
                    out.append(o);
                }
                return out;
            };
            const auto episode = {"key", "title", "show", "showId", "published", "duration", "progress", "played", "cover"};
            if (!id.isEmpty())
                return {{"episodes", pick(m_podcasts->episodes(id), episode, 500)}};
            return {{"shows", pick(m_podcasts->shows(), {"id", "title", "author", "count", "unplayed", "cover"}, 500)},
                    {"latest", pick(m_podcasts->latest(), episode, 100)},
                    {"results", pick(m_podcasts->results(), {"title", "author", "genre", "count", "feed", "cover"}, 50)},
                    {"busy", m_podcasts->busy()}, {"error", m_podcasts->error()}};
        }
        status = 404;
        return {};
    }

    if (method != "POST" || !rest.startsWith("api/")) {
        status = 405;
        return {};
    }
    const QString cmd = rest.mid(4);
    const QJsonObject in = QJsonDocument::fromJson(body).object();
    const QJsonValue value = in.value("value");
    // Songs: by ids, or a whole album.
    auto songs = [&] {
        if (in.contains("album"))
            return library->albumPaths(in.value("album").toString());
        if (in.contains("playlist") && m_playlists)
            return m_playlists->paths(in.value("playlist").toString());
        return pathsFor(in.value("ids"));
    };
    if (cmd == "toggle")
        m_player->togglePlay();
    else if (cmd == "next")
        m_player->next();
    else if (cmd == "previous")
        m_player->previous();
    else if (cmd == "seek" && value.isDouble())
        m_player->seek(std::max(0.0, value.toDouble()));
    else if (cmd == "volume" && value.isDouble())
        m_player->setVolume(std::clamp(value.toDouble(), 0.0, 100.0) / 100);
    else if (cmd == "play" && value.isDouble())
        m_player->playAt(value.toInt());
    else if (cmd == "pause")
        m_player->pause();
    else if (cmd == "resume")
        m_player->play();
    else if (cmd == "output" && m_audio && value.toString() == "phone")
        m_audio->choose(QString::fromLatin1(AudioOutput::Phone));
    else if (cmd == "output" && m_audio && value.toString() == "computer")
        m_audio->chooseComputer();
    else if (cmd == "playSongs") {
        const QStringList paths = songs();
        if (paths.isEmpty()) {
            status = 404;
            return {{"error", "nothing to play"}};
        }
        m_player->playPaths(paths, std::clamp(in.value("start").toInt(), 0, int(paths.size()) - 1));
        if (in.value("shuffle").toBool())
            m_player->setShuffle(true);
    } else if (cmd == "enqueue")
        m_player->enqueue(songs());
    else if (cmd == "playNext")
        m_player->playNext(songs());
    else if (cmd == "remove" && value.isDouble())
        m_player->removeAt(value.toInt());
    else if (cmd == "move" && in.value("from").isDouble() && in.value("to").isDouble())
        m_player->move(in.value("from").toInt(), in.value("to").toInt());
    else if (cmd == "clear")
        m_player->clearQueue();
    else if (cmd == "undo")
        m_player->undo();
    else if (cmd == "shuffle" && value.isBool())
        m_player->setShuffle(value.toBool());
    else if (cmd == "repeat" && value.isDouble())
        m_player->setRepeat(std::clamp(value.toInt(), 0, 2));
    else if (cmd == "blend" && value.isBool())
        m_player->setBlend(value.toBool());
    else if (cmd == "mono" && value.isBool())
        m_player->setMono(value.toBool());
    else if (cmd == "normalize" && value.isBool())
        m_player->setNormalize(value.toBool());
    else if (cmd == "speed" && value.isDouble())
        m_player->setSpeed(std::clamp(value.toDouble(), 0.5, 2.0));
    else if (cmd == "sleep" && value.isDouble()) {
        if (value.toInt() > 0)
            m_player->startSleep(std::min(value.toInt(), 600));
        else
            m_player->cancelSleep();
    } else if (cmd == "eq" && value.isString()) {
        if (value.toString().isEmpty())
            m_player->setEqEnabled(false);
        else if (m_player->eqPresets().contains(value.toString())) {
            m_player->applyEqPreset(value.toString());
            m_player->setEqEnabled(true);
        }
    } else if (cmd == "playlistAdd" && m_playlists) {
        const QStringList paths = pathsFor(in.value("ids"));
        if (in.value("id").toString().isEmpty())
            m_playlists->create(in.value("name").toString().left(120).trimmed().isEmpty()
                                    ? tr("From my phone")
                                    : in.value("name").toString().left(120).trimmed(),
                                paths);
        else
            m_playlists->add(in.value("id").toString(), paths);
    } else if (cmd == "radioSearch" && m_radio) {
        if (value.toString().trimmed().isEmpty())
            m_radio->loadPopular();
        else
            m_radio->search(value.toString().left(200));
    } else if ((cmd == "radioPlay" || cmd == "radioQueue" || cmd == "radioStar") && m_radio) {
        const QVariantMap s = station(value.toString());
        if (s.isEmpty()) {
            status = 404;
            return {{"error", "no such station"}};
        }
        if (cmd == "radioPlay")
            m_radio->play(s);
        else if (cmd == "radioQueue")
            m_radio->enqueue(s);
        else
            m_radio->toggleFavourite(s);
    } else if (cmd == "recapPlaylist" && m_recap && m_playlists) {
        const QString kind = in.value("kind").toString(), key = in.value("key").toString().left(16);
        const QStringList paths = m_recap->topPaths(kind, key);
        if (paths.isEmpty()) {
            status = 404;
            return {{"error", "no songs in that recap"}};
        }
        m_playlists->create(tr("Recap · %1").arg(m_recap->json(kind, key).value("label").toString()), paths);
    } else if (cmd == "radioTravel" && m_radio && value.isBool())
        m_radio->travel(value.toBool());
    else if (cmd == "radioTravelMinutes" && m_radio && value.isDouble())
        m_radio->setTravelMinutes(value.toInt());
    else if (cmd == "podcastSearch" && m_podcasts)
        m_podcasts->search(value.toString().left(200));
    else if (cmd == "podcastSubscribe" && m_podcasts) {
        // Only a feed the directory just offered, not any address.
        bool offered = false;
        for (const QVariant &r : m_podcasts->results())
            offered = offered || r.toMap().value("feed").toString() == value.toString();
        if (!offered) {
            status = 404;
            return {{"error", "search for it first"}};
        }
        m_podcasts->subscribe(value.toString());
    } else if (cmd == "podcastUnsubscribe" && m_podcasts)
        m_podcasts->unsubscribe(value.toString());
    else if (cmd == "podcastPlay" && m_podcasts)
        m_podcasts->play(value.toString());
    else if (cmd == "podcastQueue" && m_podcasts)
        m_podcasts->enqueue(value.toString());
    else if (cmd == "podcastPlayed" && m_podcasts)
        m_podcasts->markPlayed(value.toString(), in.value("played").toBool(true));
    else if (cmd == "podcastRefresh" && m_podcasts)
        m_podcasts->refresh(true);
    else if (cmd == "theme" && m_theme && value.isString()) {
        // Only a theme api/themes offers; the whole desktop follows.
        if (!m_theme->apply(value.toString().left(64))) {
            status = 409;
            return {{"error", "can't switch to that theme now"}};
        }
    } else {
        status = 400;
        return {{"error", "unknown"}};
    }
    return {{"ok", true}};
}

void PhoneRemote::setSources(Playlists *playlists, Radio *radio, Podcasts *podcasts, Theme *theme) {
    m_playlists = playlists;
    m_radio = radio;
    m_podcasts = podcasts;
    m_theme = theme;
}

void PhoneRemote::setAudio(AudioOutput *audio) {
    m_audio = audio;
    connect(audio, &AudioOutput::phoneChunk, this, &PhoneRemote::send);
    audio->setPhoneAvailable(m_enabled);
}

namespace {
// The page names its streams with a short random word, so its visual can
// ask how far into its own stream the phone is. Anything else is ignored.
QString cleanNonce(const QString &nonce) {
    if (nonce.isEmpty() || nonce.size() > 32)
        return {};
    for (const QChar c : nonce)
        if (!(c.isLetterOrNumber() && c.unicode() < 128))
            return {};
    return nonce;
}
}

void PhoneRemote::listen(QTcpSocket *socket, const QString &nonce) {
    socket->setProperty("listening", true);
    m_nonces.insert(socket, cleanNonce(nonce));
    m_sent.insert(socket, 0);
    // Endless, like an internet radio station: no length, ends when either
    // side closes. Only MP3 frames go out: no titles, no paths.
    socket->write("HTTP/1.1 200 OK\r\nContent-Type: audio/mpeg\r\nCache-Control: no-store\r\n"
                  "X-Content-Type-Options: nosniff\r\nReferrer-Policy: no-referrer\r\nConnection: close\r\n\r\n");
    // A reloaded page leaves its old stream behind for a while; keep a few.
    while (m_listeners.size() >= 4)
        m_listeners.takeFirst()->abort();
    m_listeners << socket;
    connect(socket, &QTcpSocket::disconnected, this, [this, socket] {
        m_listeners.removeAll(socket);
        m_nonces.remove(socket);
        m_sent.remove(socket);
    });
}

void PhoneRemote::send(const QByteArray &mp3) {
    for (QTcpSocket *s : QList<QTcpSocket *>(m_listeners)) {
        // A phone that fell ten seconds behind (a dead connection the
        // system hasn't noticed yet) is let go rather than buffered forever.
        if (s->bytesToWrite() > (PhoneAudioBacklog)) {
            s->abort();
        } else {
            s->write(mp3);
            m_sent[s] += mp3.size();
        }
    }
}

void PhoneRemote::setSpectrum(Spectrum *spectrum) {
    m_spectrum = spectrum;
    connect(spectrum, &Spectrum::updated, this, &PhoneRemote::sendVisual);
}

QByteArray PhoneRemote::scopeTrace(const std::vector<float> &wave) {
    constexpr int Columns = 128;
    QByteArray out(Columns, char(128));
    if (wave.size() < 4)
        return out;
    size_t start = wave.size() / 2;
    for (size_t i = wave.size() / 2; i + 1 < wave.size() && i < wave.size() / 2 + 600; ++i)
        if (wave[i] <= 0 && wave[i + 1] > 0) {
            start = i;
            break;
        }
    const size_t span = std::min<size_t>(wave.size() - start, 720);
    for (int x = 0; x < Columns; ++x) {
        const size_t a = start + size_t(double(x) / Columns * span), b = start + size_t(double(x + 1) / Columns * span);
        float sum = 0;
        size_t n = 0;
        for (size_t i = a; i < std::max(a + 1, b) && i < wave.size(); ++i, ++n)
            sum += wave[i];
        const float v = n ? sum / float(n) : 0;
        out[x] = char(std::clamp(int(std::lround(128 + v * 127)), 1, 255));
    }
    return out;
}

// The phone's visualiser: Server-Sent Events, up to 30 a second while the
// music plays, each the spectrum's 64 bands (a byte each), the beat and the
// loudness, and for the Phosphor visual a scope trace. Numbers only: no
// titles, no paths. `n` names the phone's own audio stream: each frame then
// says where in that stream it belongs, so a phone that hears the music a
// couple of seconds late shows it in time with what it hears.
void PhoneRemote::watch(QTcpSocket *socket, const QUrlQuery &query) {
    socket->setProperty("listening", true);
    socket->write("HTTP/1.1 200 OK\r\nContent-Type: text/event-stream\r\nCache-Control: no-store\r\n"
                  "X-Content-Type-Options: nosniff\r\nReferrer-Policy: no-referrer\r\nX-Accel-Buffering: no\r\n"
                  "Connection: close\r\n\r\nretry: 2000\n\n");
    while (m_watchers.size() >= 4)
        m_watchers.takeFirst().socket->abort();
    const int fps = std::clamp(query.queryItemValue("fps").toInt(), 5, 30);
    m_watchers << Watcher{socket, cleanNonce(query.queryItemValue("n")), query.queryItemValue("wave") == "1",
                          1000 / (query.hasQueryItem("fps") ? fps : 30), 0};
    connect(socket, &QTcpSocket::disconnected, this, [this, socket] {
        m_watchers.removeIf([socket](const Watcher &w) { return w.socket == socket; });
        if (m_watchers.isEmpty()) {
            m_keepAlive.stop();
            if (m_spectrum)
                m_spectrum->setRemote(false);
        }
    });
    m_spectrum->setRemote(true);
    m_keepAlive.start();
}

void PhoneRemote::sendVisual() {
    if (m_watchers.isEmpty() || !m_spectrum)
        return;
    const qint64 now = m_clock.elapsed();
    QByteArray head, bands, trace;
    for (Watcher &w : m_watchers) {
        if (now < w.due)
            continue;
        // The spectrum ticks every 16 ms: half a tick's slack keeps 30 a
        // second at every other tick instead of every one.
        w.due = w.due + w.every > now ? w.due + w.every : now + w.every - 8;
        // A phone that stopped reading is let go before it piles up.
        if (w.socket->bytesToWrite() > 256 * 1024) {
            w.socket->abort();
            continue;
        }
        if (w.socket->bytesToWrite() > 32 * 1024)
            continue;
        if (head.isEmpty()) {
            QByteArray b(Spectrum::Bands, 0);
            const auto &values = m_spectrum->bands();
            for (int i = 0; i < Spectrum::Bands && i < int(values.size()); ++i)
                b[i] = char(std::clamp(int(std::lround(values[size_t(i)] * 255)), 0, 255));
            bands = b.toBase64();
            head = QByteArray::number(now) + ',';
        }
        double at = -1;
        if (!w.nonce.isEmpty())
            for (int i = int(m_listeners.size()) - 1; i >= 0; --i)
                if (m_nonces.value(m_listeners[i]) == w.nonce) {
                    at = double(m_sent.value(m_listeners[i])) / (PhoneAudio::Bitrate * 1000 / 8);
                    break;
                }
        QByteArray line = "data: " + head + QByteArray::number(at, 'f', 3) + ',' +
                          QByteArray::number(std::clamp(int(std::lround(m_spectrum->pulse() * 255)), 0, 255)) + ',' +
                          QByteArray::number(std::clamp(int(std::lround(m_spectrum->level() * 255)), 0, 255)) + ',' + bands;
        if (w.wave) {
            if (trace.isEmpty())
                trace = scopeTrace(m_spectrum->wave()).toBase64();
            line += ',' + trace;
        }
        w.socket->write(line + "\n\n");
    }
}

QString PhoneRemote::tailscaleTool() const {
    return m_tailscaleSet ? m_tailscaleTool : Safety::systemTool("tailscale");
}

void PhoneRemote::readTailscale() {
    auto *ts = new QProcess(this);
    connect(ts, &QProcess::finished, this, [this, ts] {
        ts->deleteLater();
        const QJsonObject d = QJsonDocument::fromJson(ts->readAllStandardOutput().left(4 << 20)).object();
        const QJsonObject self = d.value("Self").toObject();
        QString host = self.value("DNSName").toString();
        while (host.endsWith('.'))
            host.chop(1);
        const QString user = QString::number(qint64(self.value("UserID").toDouble()));
        m_owner = d.value("User").toObject().value(user).toObject().value("LoginName").toString();
        m_host = host;
        emit changed();
    });
    const QString tool = tailscaleTool();
    if (tool.isEmpty()) {
        ts->deleteLater();
        return;
    }
    ts->start(tool, {"status", "--json"});
}

void PhoneRemote::share() {
    if (!m_enabled)
        setEnabled(true);
    const QString tool = tailscaleTool();
    if (tool.isEmpty() || !m_server.isListening()) {
        m_error = tr("Tailscale isn't installed, so the remote stays on this computer.");
        emit changed();
        return;
    }
    if (!openTailnet()) {
        m_error = tr("CymtX couldn't open the phone remote: %1").arg(m_tailnet.errorString());
        emit changed();
        return;
    }
    auto *serve = new QProcess(this);
    connect(serve, &QProcess::finished, this, [this, serve](int code) {
        serve->deleteLater();
        m_shared = code == 0;
        m_error = m_shared ? QString()
                           : tr("tailscale serve said: %1").arg(QString::fromUtf8(serve->readAllStandardError()).simplified().left(200));
        save();
        readTailscale();
        emit changed();
    });
    // Tailnet only, never Funnel; under /cymtx beside anything else served,
    // to the listener that requires the tailnet login.
    serve->start(tool, {"serve", "--bg", "--set-path", "/cymtx", QString("http://127.0.0.1:%1").arg(m_tailnet.serverPort())});
}

void PhoneRemote::unshare() {
    const QString tool = tailscaleTool();
    if (tool.isEmpty())
        return;
    auto *off = new QProcess(this);
    connect(off, &QProcess::finished, off, &QObject::deleteLater);
    off->start(tool, {"serve", "--bg", "--set-path", "/cymtx", "off"});
    m_tailnet.close();
    m_shared = false;
    save();
    emit changed();
}

void PhoneRemote::rotate() {
    m_token = randomToken();
    save();
    emit changed();
}

QJsonObject PhoneRemote::command(const QStringList &args) {
    const QString what = args.value(0);
    if (what == "on")
        setEnabled(true);
    else if (what == "off")
        setEnabled(false);
    else if (what == "share")
        share();
    else if (what == "unshare")
        unshare();
    else if (what == "rotate")
        rotate();
    else if (!what.isEmpty() && what != "status")
        return {{"ok", false}, {"error", "phone takes: on, off, share, unshare, rotate, status"}};
    QJsonArray lines;
    lines.append(m_enabled ? "Phone remote: on, on this computer at " + link() : QString("Phone remote: off (cymtx phone on)"));
    if (m_enabled)
        lines.append(m_shared ? "On your tailnet: " + phoneLink() : QString("Not on your tailnet (cymtx phone share)"));
    if (!m_error.isEmpty())
        lines.append(m_error);
    return {{"ok", true}, {"lines", lines}};
}

void PhoneRemote::save() {
    QDir().mkpath(QFileInfo(m_file).absolutePath());
    QSaveFile out(m_file);
    if (!out.open(QIODevice::WriteOnly))
        return;
    out.setPermissions(QFile::ReadOwner | QFile::WriteOwner);  // the token opens the remote
    out.write(QJsonDocument(QJsonObject{{"enabled", m_enabled}, {"shared", m_shared}, {"token", m_token},
                                        {"port", int(m_savedPort)}, {"tailnetPort", int(m_savedTailnetPort)}})
                  .toJson(QJsonDocument::Compact));
    out.commit();
}

void PhoneRemote::load() {
    QFile in(m_file);
    if (!in.open(QIODevice::ReadOnly) || in.size() > 65536)
        return;
    const QJsonObject o = QJsonDocument::fromJson(in.readAll()).object();
    m_enabled = o.value("enabled").toBool();
    m_shared = o.value("shared").toBool();
    m_token = o.value("token").toString().left(64);
    const int port = o.value("port").toInt();
    m_savedPort = port > 1024 && port < 65536 ? quint16(port) : 0;
    const int tailnetPort = o.value("tailnetPort").toInt();
    m_savedTailnetPort = tailnetPort > 1024 && tailnetPort < 65536 ? quint16(tailnetPort) : 0;
}
