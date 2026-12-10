#include "spotify.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QSysInfo>
#include <QTcpSocket>
#include <QUrlQuery>
#include "capture.h"
#include "follow.h"
#include "library.h"
#include "net.h"
#include "safety.h"
#include "websocket.h"

namespace {
const char *Scopes = "playlist-read-private playlist-read-collaborative user-library-read user-read-private";
constexpr int ExitExpired = 10;   // Soloist's 90-day build has run out
constexpr int MaxTracks = 500;

QString clean(const QString &text, int length = 300) {
    QString t = text.simplified();
    t.remove(QRegularExpression(QStringLiteral("[\\x00-\\x1f\\x7f]")));
    return t.left(length);
}

QString randomText(int length) {
    static const char alphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-._~";
    QString out;
    for (int i = 0; i < length; ++i)
        out += QChar(alphabet[QRandomGenerator::system()->bounded(int(sizeof alphabet) - 1)]);
    return out;
}

QString coverId(const QString &url) {
    if (!Net::allowedUrl(QUrl(url)))
        return {};
    const QString id = "s" + QString::fromLatin1(QCryptographicHash::hash(url.toUtf8(), QCryptographicHash::Sha1).toHex().left(24));
    Covers::addRemote(id, QUrl(url), {});
    return id;
}

QString firstImage(const QJsonObject &o) {
    return o.value("images").toArray().first().toObject().value("url").toString();
}

// The Soloist archives Spotify publishes. Spotify replaces each archive in
// place at the same address and publishes no checksums, so a hash pinned
// here would refuse every new Soloist. What is checked instead: the archive
// came over https from Spotify's own host, after every redirect, so TLS
// vouches that Spotify served it. Its SHA-256 is kept next to the program.
const char *SoloistHost = "soloist-builds.spotifycdn.com";
struct SoloistBuild {
    const char *arch, *archive;
};
constexpr SoloistBuild SoloistBuilds[] = {
    {"x86_64", "soloist_release_x86_64.tar.gz"},
    {"arm64", "soloist_release_arm64.tar.gz"},
    {"arm", "soloist_release_arm32.tar.gz"},
};

const SoloistBuild *soloistBuild() {
    const QString arch = QSysInfo::currentCpuArchitecture();
    for (const SoloistBuild &b : SoloistBuilds)
        if (arch == QLatin1String(b.arch))
            return &b;
    return nullptr;
}

bool spotifyId(const QString &id) {
    static const QRegularExpression shape(QStringLiteral("^[A-Za-z0-9]{1,64}$"));
    return shape.match(id).hasMatch();
}
} // namespace

Spotify::Spotify(Player *player, const QString &configDirectory, const QString &dataDirectory, QObject *parent)
    : QObject(parent), m_player(player) {
    const QString config = configDirectory.isEmpty()
                               ? QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + "/cymtx"
                               : configDirectory;
    m_file = config + "/spotify.json";
    m_dir = dataDirectory.isEmpty()
                ? QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/cymtx/soloist"
                : dataDirectory;
    load();
    m_callbackTimeout.setSingleShot(true);
    m_callbackTimeout.setInterval(5 * 60 * 1000);
    connect(&m_callbackTimeout, &QTimer::timeout, this, [this] {
        m_callback.close();
        fail(tr("Spotify sign-in timed out. Try again."));
    });
    connect(&m_callback, &QTcpServer::newConnection, this, [this] {
        while (QTcpSocket *s = m_callback.nextPendingConnection()) {
            connect(s, &QTcpSocket::disconnected, s, &QObject::deleteLater);
            connect(s, &QTcpSocket::readyRead, s, [this, s] {
                const QByteArray head = s->peek(8192);
                if (!head.contains("\r\n\r\n") && head.size() < 8192)
                    return;
                s->readAll();
                const QList<QByteArray> line = head.left(head.indexOf('\r')).split(' ');
                const QUrl url(QString::fromLatin1(line.value(1)));
                const QUrlQuery q(url);
                const bool ours = line.value(0) == "GET" && url.path() == "/callback" &&
                                  q.queryItemValue("state") == m_state && !m_state.isEmpty();
                const QString code = q.queryItemValue("code");
                s->write(QByteArray("HTTP/1.1 200 OK\r\nContent-Type: text/plain; charset=utf-8\r\nConnection: close\r\n\r\n") +
                         (ours && !code.isEmpty() ? "Signed in to Spotify. You can close this tab and go back to CymtX.\n"
                                                  : "CymtX didn't expect this. Close the tab and try again from CymtX.\n"));
                s->disconnectFromHost();
                if (!ours)
                    return;
                m_callback.close();
                m_callbackTimeout.stop();
                m_state.clear();
                if (code.isEmpty()) {
                    fail(tr("Spotify sign-in was cancelled."));
                    return;
                }
                token({{"grant_type", "authorization_code"}, {"code", code}, {"redirect_uri", redirectUri()},
                       {"client_id", m_clientId}, {"code_verifier", m_verifier}},
                      [this](const QString &) {
                          say(tr("Signed in to Spotify."));
                          loadLibrary();
                      });
            });
        }
    });
    m_endpointPoll.setInterval(100);
    connect(&m_endpointPoll, &QTimer::timeout, this, [this] {
        QString host;
        quint16 port = 0;
        if (readEndpoint(m_dir + "/data", host, port)) {
            m_endpointPoll.stop();
            m_socket = std::make_unique<WebSocket>();
            connect(m_socket.get(), &WebSocket::opened, this, [this] { send({{"command", "get_state"}}); });
            connect(m_socket.get(), &WebSocket::text, this,
                    [this](const QByteArray &t) { onEvent(QJsonDocument::fromJson(t).object()); });
            connect(m_socket.get(), &WebSocket::closed, this, [this](const QString &why) {
                m_loggedIn = false;
                say(tr("Soloist's connection closed (%1).").arg(why));
                emit stateChanged();
            });
            m_socket->open(host, port);
        } else if (++m_endpointTries > 150) {
            m_endpointPoll.stop();
            fail(tr("Soloist didn't start its control socket."));
        }
    });
    m_capturePoll.setInterval(1000);
    connect(&m_capturePoll, &QTimer::timeout, this, &Spotify::ensureCapture);
    if (m_player)
        connect(m_player, &Player::followEnded, this, &Spotify::release);
}

Spotify::~Spotify() {
    m_capture.reset();
    if (m_daemon) {
        m_daemon->terminate();
        m_daemon->waitForFinished(2000);
    }
}

QString Spotify::downloadUrl() {
    const SoloistBuild *b = soloistBuild();
    return b ? "https://" + QString::fromLatin1(SoloistHost) + "/" + QString::fromLatin1(b->archive) : QString();
}

bool Spotify::trustedDownload(const QUrl &finalUrl) {
    return finalUrl.scheme() == "https" && finalUrl.host() == QLatin1String(SoloistHost)
           && finalUrl.port(443) == 443 && finalUrl.userInfo().isEmpty();
}

QString Spotify::challenge(const QString &verifier) {
    return QString::fromLatin1(QCryptographicHash::hash(verifier.toLatin1(), QCryptographicHash::Sha256)
                                   .toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals));
}

QVariantMap Spotify::parseTrack(const QJsonObject &o) {
    const QString uri = o.value("uri").toString();
    if (!uri.startsWith("spotify:track:") || !spotifyId(uri.mid(14)))
        return {};
    QStringList artists;
    for (const QJsonValue &a : o.value("artists").toArray())
        artists << clean(a.toObject().value("name").toString(), 120);
    const QJsonObject album = o.value("album").toObject();
    return {{"kind", "track"},
            {"uri", uri},
            {"title", clean(o.value("name").toString())},
            {"artist", artists.join(", ")},
            {"album", clean(album.value("name").toString())},
            {"duration", std::clamp(o.value("duration_ms").toDouble() / 1000, 0.0, 6.0 * 3600)},
            {"art", firstImage(album)}};
}

bool Spotify::readEndpoint(const QString &dataDir, QString &host, quint16 &port) {
    QFile a(dataDir + "/ws.addr"), p(dataDir + "/ws.port");
    if (!a.open(QIODevice::ReadOnly) || !p.open(QIODevice::ReadOnly))
        return false;
    host = QString::fromLatin1(a.read(64)).trimmed();
    bool ok = false;
    const int n = QString::fromLatin1(p.read(16)).trimmed().toInt(&ok);
    if (!ok || n <= 0 || n > 65535 || host.isEmpty())
        return false;
    port = quint16(n);
    return true;
}

QString Spotify::binary() const {
    QDirIterator it(m_dir + "/bin", {"soloist"}, QDir::Files | QDir::Executable, QDirIterator::Subdirectories);
    return it.hasNext() ? it.next() : QString();
}

bool Spotify::installed() const { return !binary().isEmpty(); }

void Spotify::setBusy(int delta) {
    m_busy = std::max(0, m_busy + delta);
    emit stateChanged();
}

void Spotify::fail(const QString &text) {
    m_error = text;
    emit stateChanged();
    if (m_player)
        emit m_player->message(text);
}

void Spotify::say(const QString &text) {
    m_note = text;
    m_error.clear();
    emit stateChanged();
}

void Spotify::setup(const QString &clientId, const QString &soloistKey) {
    static const QRegularExpression idShape(QStringLiteral("^[A-Za-z0-9]{16,64}$"));
    static const QRegularExpression keyShape(QStringLiteral("^[A-Za-z0-9._~+/=-]{8,512}$"));
    const QString id = clientId.trimmed(), key = soloistKey.trimmed();
    if (!idShape.match(id).hasMatch()) {
        fail(tr("That doesn't look like a Spotify client ID."));
        return;
    }
    if (!key.isEmpty() && !keyShape.match(key).hasMatch()) {
        fail(tr("That doesn't look like a Soloist API key."));
        return;
    }
    if (id != m_clientId) {
        m_refresh.clear();
        m_access.clear();
    }
    m_clientId = id;
    save();
    if (key.isEmpty()) {
        say(tr("Saved."));
        return;
    }
    m_pendingKey = key;  // memory only, until Soloist has it
    if (installed())
        storeKey();
    else
        say(tr("Saved. Next: download Soloist from Spotify; your key goes to it then."));
}

void Spotify::storeKey() {
    if (m_pendingKey.isEmpty() || !installed())
        return;
    auto *setup = new QProcess(this);
    setup->setProcessChannelMode(QProcess::SeparateChannels);
    setup->setStandardOutputFile(QProcess::nullDevice());
    connect(setup, &QProcess::started, setup, [this, setup] {
        // On its standard input, never its command line.
        setup->write(m_pendingKey.toUtf8() + "\n");
        setup->closeWriteChannel();
    });
    connect(setup, &QProcess::finished, this, [this, setup](int code, QProcess::ExitStatus status) {
        setup->deleteLater();
        setBusy(-1);
        if (status == QProcess::NormalExit && code == 0) {
            m_keyStored = true;
            m_pendingKey.clear();
            save();
            say(tr("Soloist keeps your key now; CymtX doesn't. Next: pair it with your Spotify account."));
        } else if (code == ExitExpired) {
            fail(tr("This Soloist build has expired (Spotify's builds last 90 days). Download it again."));
        } else {
            // Older Soloist only takes the key on its command line, where
            // other programs can read it. CymtX won't do that.
            fail(tr("This Soloist can't take your key privately. Download Soloist again for version 1.4.0 or later; CymtX won't put your key on a command line."));
        }
    });
    setBusy(1);
    setup->start(binary(), {"setup-api-key", "--data-dir", m_dir + "/data"});
}

void Spotify::forget() {
    release();
    if (m_daemon)
        m_daemon->terminate();
    m_clientId.clear();
    m_pendingKey.clear();
    m_keyStored = false;
    m_refresh.clear();
    m_access.clear();
    m_playlists.clear();
    m_albums.clear();
    m_tracks.clear();
    save();
    emit listsChanged();
    emit tracksChanged();
    // Soloist's own copy of the key, and its session, live in the data
    // folder CymtX gives it: they go too.
    if (m_daemon)
        m_daemon->waitForFinished(2000);
    QDir(m_dir + "/data").removeRecursively();
    say(tr("Your Spotify keys are gone from this computer."));
}

void Spotify::install() {
    const QString url = downloadUrl();
    if (url.isEmpty()) {
        fail(tr("Spotify doesn't make Soloist for this computer's processor."));
        return;
    }
    Net::Request r;
    r.url = QUrl(url);
    r.maxBytes = 256 << 20;
    r.timeoutMs = 120000;
    setBusy(1);
    say(tr("Downloading Soloist from Spotify…"));
    Net::fetch(r, this, [this](const Net::Reply &reply) {
        setBusy(-1);
        if (!reply.ok()) {
            fail(tr("The download from Spotify failed: %1").arg(reply.error));
            return;
        }
        // Checked before anything is written: only from Spotify's own host.
        if (!trustedDownload(reply.finalUrl)) {
            fail(tr("The Soloist download didn't come from Spotify's own server, so CymtX won't install it."));
            return;
        }
        QDir().mkpath(m_dir);
        QDir(m_dir + "/bin").removeRecursively();
        QDir().mkpath(m_dir + "/bin");
        const QString archive = m_dir + "/soloist.tar.gz";
        QFile f(archive);
        if (!f.open(QIODevice::WriteOnly) || f.write(reply.body) != reply.body.size()) {
            fail(tr("CymtX couldn't save the download."));
            return;
        }
        f.close();
        // A record of exactly which build was installed, for anyone checking.
        QFile sum(m_dir + "/bin/soloist.tar.gz.sha256");
        if (sum.open(QIODevice::WriteOnly))
            sum.write(QCryptographicHash::hash(reply.body, QCryptographicHash::Sha256).toHex() + "  " + reply.finalUrl.toString().toUtf8() + "\n");
        auto *tar = new QProcess(this);
        connect(tar, &QProcess::finished, this, [this, tar, archive](int code) {
            tar->deleteLater();
            QFile::remove(archive);
            const QString bin = binary();
            if (code != 0 || bin.isEmpty()) {
                fail(tr("The Soloist download didn't unpack."));
                return;
            }
            QFile::setPermissions(bin, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
            say(tr("Soloist is ready. Next: pair it with your Spotify account."));
            storeKey();  // a key typed before the download goes to it now
        });
        // GNU tar refuses names with ".." and strips a leading "/".
        tar->start(Safety::systemTool("tar"), {"-xzf", archive, "-C", m_dir + "/bin", "--no-same-owner"});
    });
}

void Spotify::pair() {
    if (!ready() || !installed()) {
        fail(tr("Save your client ID, download Soloist, and give it your key first."));
        return;
    }
    QDir().mkpath(m_dir + "/data");
    QDir().mkpath(m_dir + "/cache");
    auto *pairing = new QProcess(this);
    pairing->setProcessChannelMode(QProcess::SeparateChannels);
    connect(pairing, &QProcess::readyReadStandardError, this, [this, pairing] {
        // Soloist tells you what to do on its error stream; the key is never
        // printed, but is masked here in case.
        QString text = clean(QString::fromUtf8(pairing->readAllStandardError()), 400);
        if (!m_pendingKey.isEmpty())
            text.replace(m_pendingKey, "********");
        if (!text.isEmpty())
            say(text);
    });
    connect(pairing, &QProcess::finished, this, [this, pairing](int code) {
        pairing->deleteLater();
        setBusy(-1);
        if (code == 0)
            say(tr("Paired. Next: sign in to browse your music."));
        else if (code == ExitExpired)
            fail(tr("This Soloist build has expired (Spotify's builds last 90 days). Download it again."));
        else
            fail(tr("Pairing didn't finish (Soloist exited with %1).").arg(code));
    });
    setBusy(1);
    say(tr("Pairing: open Spotify on your phone or computer and follow what it asks."));
    // No --api-key: Soloist uses the key it stored from setup-api-key.
    pairing->start(binary(), {"--device-name", "CymtX", "--data-dir", m_dir + "/data",
                              "--cache-dir", m_dir + "/cache", "--pair"});
}

void Spotify::signIn() {
    if (m_clientId.isEmpty()) {
        fail(tr("Enter your client ID first."));
        return;
    }
    m_callback.close();
    if (!m_callback.listen(QHostAddress::LocalHost, CallbackPort)) {
        fail(tr("Port %1 is busy, so Spotify can't send you back to CymtX.").arg(CallbackPort));
        return;
    }
    m_verifier = randomText(64);
    m_state = randomText(24);
    QUrlQuery q;
    q.addQueryItem("client_id", m_clientId);
    q.addQueryItem("response_type", "code");
    q.addQueryItem("redirect_uri", redirectUri());
    q.addQueryItem("code_challenge_method", "S256");
    q.addQueryItem("code_challenge", challenge(m_verifier));
    q.addQueryItem("scope", Scopes);
    q.addQueryItem("state", m_state);
    QUrl url("https://accounts.spotify.com/authorize");
    url.setQuery(q);
    m_callbackTimeout.start();
    say(tr("Finish signing in in your browser."));
    emit openLink(url.toString(QUrl::FullyEncoded));
}

void Spotify::token(const QList<QPair<QString, QString>> &form, std::function<void(const QString &)> then) {
    QUrlQuery body;
    for (const auto &[k, v] : form)
        body.addQueryItem(k, v);
    Net::Request r;
    r.url = QUrl("https://accounts.spotify.com/api/token");
    r.method = "POST";
    r.contentType = "application/x-www-form-urlencoded";
    r.body = body.toString(QUrl::FullyEncoded).toUtf8();
    r.maxBytes = 64 * 1024;
    setBusy(1);
    Net::fetch(r, this, [this, then](const Net::Reply &reply) {
        setBusy(-1);
        const QJsonObject o = QJsonDocument::fromJson(reply.body).object();
        const QString access = o.value("access_token").toString();
        if (!reply.ok() || access.isEmpty()) {
            if (reply.status == 400) {
                m_refresh.clear();
                save();
            }
            fail(tr("Spotify didn't sign you in: %1").arg(clean(o.value("error_description").toString(reply.error), 160)));
            return;
        }
        m_access = access;
        if (!o.value("refresh_token").toString().isEmpty())
            m_refresh = o.value("refresh_token").toString();
        m_expires = QDateTime::currentSecsSinceEpoch() + std::max(60, o.value("expires_in").toInt(3600));
        save();
        emit stateChanged();
        then(access);
    });
}

void Spotify::withToken(std::function<void(const QString &)> then) {
    if (!m_access.isEmpty() && QDateTime::currentSecsSinceEpoch() < m_expires - 60) {
        then(m_access);
        return;
    }
    if (m_refresh.isEmpty()) {
        fail(tr("Sign in to Spotify first."));
        return;
    }
    token({{"grant_type", "refresh_token"}, {"refresh_token", m_refresh}, {"client_id", m_clientId}}, then);
}

void Spotify::api(const QString &path, const QList<QPair<QString, QString>> &query, Done done) {
    withToken([this, path, query, done](const QString &access) {
        QUrl url("https://api.spotify.com" + path);
        QUrlQuery q;
        for (const auto &[k, v] : query)
            q.addQueryItem(k, v);
        url.setQuery(q);
        Net::Request r;
        r.url = url;
        r.headers = {{"Authorization", "Bearer " + access.toUtf8()}};
        r.maxBytes = 4 << 20;
        setBusy(1);
        Net::fetch(r, this, [this, done](const Net::Reply &reply) {
            struct Idle {
                Spotify *s;
                ~Idle() { s->setBusy(-1); }
            } idle{this};
            if (reply.status == 429) {
                done({}, tr("Spotify asks CymtX to slow down; try again in a minute."));
                return;
            }
            if (reply.status == 401)
                m_access.clear();
            if (!reply.ok()) {
                done({}, reply.error);
                return;
            }
            done(QJsonDocument::fromJson(reply.body).object(), {});
        });
    });
}

void Spotify::loadLibrary() {
    api("/v1/me/playlists", {{"limit", "50"}}, [this](const QJsonObject &o, const QString &error) {
        if (!error.isEmpty())
            return fail(tr("Couldn't read your playlists: %1").arg(error));
        QVariantList lists;
        for (const QJsonValue &v : o.value("items").toArray()) {
            const QJsonObject p = v.toObject();
            if (!spotifyId(p.value("id").toString()))
                continue;
            lists << QVariantMap{{"id", p.value("id").toString()},
                                 {"title", clean(p.value("name").toString())},
                                 {"owner", clean(p.value("owner").toObject().value("display_name").toString())},
                                 {"count", p.value("items").toObject().value("total").toInt(
                                               p.value("tracks").toObject().value("total").toInt())},
                                 {"cover", coverId(firstImage(p))}};
        }
        m_playlists = lists;
        emit listsChanged();
    });
    api("/v1/me/albums", {{"limit", "50"}}, [this](const QJsonObject &o, const QString &error) {
        if (!error.isEmpty())
            return;
        QVariantList albums;
        for (const QJsonValue &v : o.value("items").toArray()) {
            const QJsonObject a = v.toObject().value("album").toObject();
            if (!spotifyId(a.value("id").toString()))
                continue;
            QStringList artists;
            for (const QJsonValue &x : a.value("artists").toArray())
                artists << clean(x.toObject().value("name").toString(), 120);
            albums << QVariantMap{{"id", a.value("id").toString()},
                                  {"title", clean(a.value("name").toString())},
                                  {"artist", artists.join(", ")},
                                  {"cover", coverId(firstImage(a))}};
        }
        m_albums = albums;
        emit listsChanged();
    });
}

void Spotify::collectTracks(const QString &path, const QString &title, const QString &key) {
    m_tracks.clear();
    m_tracksTitle = title;
    emit tracksChanged();
    auto page = std::make_shared<std::function<void(int)>>();
    *page = [this, path, key, page](int offset) {
        api(path, {{"limit", "50"}, {"offset", QString::number(offset)}},
            [this, page, offset, key](const QJsonObject &o, const QString &error) {
                if (!error.isEmpty())
                    return fail(tr("Spotify didn't answer: %1").arg(error));
                const QJsonArray items = o.value("items").toArray();
                for (const QJsonValue &v : items) {
                    const QJsonObject wrapped = v.toObject();
                    // A playlist entry holds it under "item" (2026) or "track".
                    const QJsonObject t = key.isEmpty() ? wrapped
                                          : wrapped.contains("item") ? wrapped.value("item").toObject()
                                                                     : wrapped.value(key).toObject();
                    QVariantMap track = parseTrack(t);
                    if (track.isEmpty())
                        continue;
                    track.insert("cover", coverId(track.value("art").toString()));
                    m_tracks << track;
                }
                emit tracksChanged();
                if (!o.value("next").toString().isEmpty() && m_tracks.size() < MaxTracks && !items.isEmpty())
                    (*page)(offset + int(items.size()));
            });
    };
    (*page)(0);
}

void Spotify::openPlaylist(const QString &id, const QString &name) {
    if (spotifyId(id))
        collectTracks("/v1/playlists/" + id + "/items", clean(name), "track");
}

void Spotify::likedSongs() { collectTracks("/v1/me/tracks", tr("Liked Songs"), "track"); }

void Spotify::openAlbum(const QString &id, const QString &name) {
    if (!spotifyId(id))
        return;
    api("/v1/albums/" + id, {}, [this, name](const QJsonObject &a, const QString &error) {
        if (!error.isEmpty())
            return fail(tr("Spotify didn't answer: %1").arg(error));
        m_tracks.clear();
        m_tracksTitle = clean(name.isEmpty() ? a.value("name").toString() : name);
        for (const QJsonValue &v : a.value("tracks").toObject().value("items").toArray()) {
            QJsonObject t = v.toObject();
            t.insert("album", QJsonObject{{"name", a.value("name")}, {"images", a.value("images")}});
            QVariantMap track = parseTrack(t);
            if (track.isEmpty())
                continue;
            track.insert("cover", coverId(track.value("art").toString()));
            m_tracks << track;
        }
        emit tracksChanged();
    });
}

void Spotify::search(const QString &text) {
    const QString q = clean(text, 120);
    if (q.isEmpty())
        return;
    // Development-mode apps get at most 10 results per kind.
    api("/v1/search", {{"q", q}, {"type", "track,album"}, {"limit", "10"}},
        [this, q](const QJsonObject &o, const QString &error) {
            if (!error.isEmpty())
                return fail(tr("Spotify didn't answer: %1").arg(error));
            m_tracks.clear();
            m_tracksTitle = tr("Search: %1").arg(q);
            for (const QJsonValue &v : o.value("albums").toObject().value("items").toArray()) {
                const QJsonObject a = v.toObject();
                if (!spotifyId(a.value("id").toString()))
                    continue;
                QStringList artists;
                for (const QJsonValue &x : a.value("artists").toArray())
                    artists << clean(x.toObject().value("name").toString(), 120);
                m_tracks << QVariantMap{{"kind", "album"},
                                        {"id", a.value("id").toString()},
                                        {"title", clean(a.value("name").toString())},
                                        {"artist", artists.join(", ")},
                                        {"cover", coverId(firstImage(a))}};
            }
            for (const QJsonValue &v : o.value("tracks").toObject().value("items").toArray()) {
                QVariantMap track = parseTrack(v.toObject());
                if (track.isEmpty())
                    continue;
                track.insert("cover", coverId(track.value("art").toString()));
                m_tracks << track;
            }
            emit tracksChanged();
        });
}

void Spotify::closeList() {
    m_tracks.clear();
    m_tracksTitle.clear();
    emit tracksChanged();
}

void Spotify::connectPlayer() {
    if (!ready() || !installed()) {
        fail(tr("Save your client ID, download Soloist, and give it your key first."));
        return;
    }
    if (m_daemon && m_daemon->state() != QProcess::NotRunning)
        return;
    startDaemon();
}

void Spotify::startDaemon() {
    QDir().mkpath(m_dir + "/data");
    QDir().mkpath(m_dir + "/cache");
    QFile::remove(m_dir + "/data/ws.addr");
    QFile::remove(m_dir + "/data/ws.port");
    m_daemon = std::make_unique<QProcess>();
    m_daemon->setProcessChannelMode(QProcess::SeparateChannels);
    m_daemon->setStandardOutputFile(QProcess::nullDevice());
    connect(m_daemon.get(), &QProcess::readyReadStandardError, this, [this] {
        QString text = clean(QString::fromUtf8(m_daemon->readAllStandardError()), 400);
        if (!m_pendingKey.isEmpty())
            text.replace(m_pendingKey, "********");
        if (!text.isEmpty())
            m_note = text, emit stateChanged();
    });
    connect(m_daemon.get(), &QProcess::finished, this, [this](int code) {
        m_loggedIn = false;
        m_socket.reset();
        if (code == ExitExpired)
            fail(tr("This Soloist build has expired (Spotify's builds last 90 days). Download it again."));
        else
            say(tr("Soloist stopped."));
    });
    m_endpointTries = 0;
    m_daemon->start(binary(), {"--device-name", "CymtX", "--data-dir", m_dir + "/data",
                               "--cache-dir", m_dir + "/cache", "--cache-size", "512", "--ws", "127.0.0.1:0"});
    m_endpointPoll.start();
    say(tr("Starting Soloist…"));
}

void Spotify::send(const QJsonObject &command) {
    if (!m_socket || !m_socket->connected())
        return;
    QJsonObject c = command;
    c.insert("type", "command");
    m_socket->sendText(QJsonDocument(c).toJson(QJsonDocument::Compact));
}

void Spotify::onEvent(const QJsonObject &e) {
    const QString type = e.value("type").toString();
    auto position = [this](const QJsonObject &p) {
        if (p.isEmpty())
            return;
        m_positionMs = std::max(0.0, p.value("position_ms").toDouble());
        m_speed = p.value("speed").toDouble();
        m_since.restart();
    };
    auto item = [this](const QJsonObject &i) {
        if (i.isEmpty())
            return;
        m_itemUri = i.value("uri").toString();
        const double d = i.value("decorations").toObject().value("playback").toObject().value("duration_ms").toDouble();
        if (d > 0)
            m_durationMs = d;
    };
    if (type == "auth_state") {
        m_loggedIn = e.value("logged_in").toBool();
        say(m_loggedIn ? tr("Soloist is signed in to Spotify.") : tr("Soloist isn't paired yet."));
    } else if (type == "playback_state") {
        m_status = e.value("status").toString();
        item(e.value("item").toObject());
        position(e.value("position").toObject());
    } else if (type == "playback_changed") {
        m_status = e.value("status").toString();
    } else if (type == "track_changed") {
        item(e.value("item").toObject());
    } else if (type == "position_sync") {
        position(e.value("position").toObject());
    } else if (type == "error") {
        fail(tr("Soloist: %1").arg(clean(e.value("message").toString(), 200)));
    }
    if (m_status == "playing")
        m_started = true;
    // A song that played to its end: on to the next one in CymtX's list.
    if (m_started && !m_userPaused && m_status == "paused" && m_speed == 0 && m_durationMs > 0 &&
        externalPosition() * 1000 >= m_durationMs - 2500 && m_index + 1 < m_queue.size()) {
        playIndex(m_index + 1);
        return;
    }
    if (m_player && m_player->external() == this)
        m_player->externalChanged(type == "track_changed" || type == "playback_state");
    emit stateChanged();
}

void Spotify::play(const QVariantList &tracks, int index) {
    QVariantList playable;
    for (const QVariant &v : tracks)
        if (v.toMap().value("kind").toString() == "track")
            playable << v;
    if (playable.isEmpty())
        return;
    // `index` counts within `tracks`; find that track among the playable.
    const QString uri = tracks.value(index).toMap().value("uri").toString();
    int at = 0;
    for (int i = 0; i < playable.size(); ++i)
        if (playable[i].toMap().value("uri").toString() == uri)
            at = i;
    m_queue = playable;
    playIndex(at);
}

void Spotify::playIndex(int index) {
    if (index < 0 || index >= m_queue.size())
        return;
    if (!m_socket || !m_socket->connected()) {
        connectPlayer();
        fail(tr("Soloist is starting; press play again in a moment."));
        return;
    }
    m_index = index;
    const QVariantMap t = m_queue[index].toMap();
    m_cover = t.value("cover").toString();
    m_durationMs = t.value("duration").toDouble() * 1000;
    m_positionMs = 0;
    m_speed = 0;
    m_started = false;
    m_userPaused = false;
    send({{"command", "play"}, {"uri", t.value("uri").toString()}});
    if (m_player && m_player->external() != this) {
        m_player->pause();
        m_player->engine().setExternalTap(true);
        m_player->setExternal(this);
        m_capturePoll.start();
    } else if (m_player) {
        m_player->externalChanged(true);
    }
}

void Spotify::release() {
    m_capturePoll.stop();
    m_capture.reset();
    if (m_player && m_player->external() == this) {
        if (m_status == "playing")
            send({{"command", "pause"}});
        m_player->setExternal(nullptr);
        m_player->engine().setExternalTap(false);
    }
}

void Spotify::ensureCapture() {
    if ((m_capture && !m_capture->ended()) || m_finding || !m_daemon || !m_player)
        return;
    m_finding = true;
    auto *dump = new QProcess(this);
    const qint64 pid = m_daemon->processId();
    connect(dump, &QProcess::finished, this, [this, dump, pid] {
        dump->deleteLater();
        m_finding = false;
        if (!m_player || m_player->external() != this)
            return;
        const QString serial = Follow::pickStream(Follow::parseStreams(dump->readAllStandardOutput().left(16 << 20)), pid,
                                                  "soloist", "Soloist", [](qint64) -> qint64 { return 0; });
        if (!serial.isEmpty()) {
            m_capture = std::make_unique<Capture>(&m_player->engine().tap(), serial, false);
            m_capture->start();
        }
    });
    dump->start(Safety::systemTool("pw-dump"), {});
}

QString Spotify::externalKey() const { return m_itemUri.isEmpty() ? QStringLiteral("spotify:") : m_itemUri; }

QString Spotify::externalTitle() const {
    return m_index >= 0 && m_index < m_queue.size() ? m_queue[m_index].toMap().value("title").toString() : QStringLiteral("Spotify");
}

QString Spotify::externalArtist() const {
    return m_index >= 0 && m_index < m_queue.size() ? m_queue[m_index].toMap().value("artist").toString() : QString();
}

QString Spotify::externalAlbum() const {
    return m_index >= 0 && m_index < m_queue.size() ? m_queue[m_index].toMap().value("album").toString() : QString();
}

double Spotify::externalPosition() const {
    const double ms = m_positionMs + (m_speed > 0 && m_since.isValid() ? m_since.elapsed() * m_speed : 0);
    return std::min(ms, m_durationMs > 0 ? m_durationMs : ms) / 1000;
}

double Spotify::externalDuration() const { return m_durationMs / 1000; }

void Spotify::externalToggle() {
    if (m_status == "playing") {
        m_userPaused = true;
        send({{"command", "pause"}});
    } else {
        m_userPaused = false;
        send({{"command", "play"}});
    }
}

void Spotify::externalPrevious() {
    if (externalPosition() > 3)
        externalSeek(0);
    else
        playIndex(m_index - 1);
}

void Spotify::externalSeek(double seconds) {
    send({{"command", "seek"}, {"position_ms", qint64(std::max(0.0, seconds) * 1000)}});
    m_positionMs = seconds * 1000;
    m_since.restart();
}

QJsonObject Spotify::command(const QStringList &args) {
    const QString what = args.value(0);
    auto lines = [](const QStringList &l) { return QJsonObject{{"ok", true}, {"lines", QJsonArray::fromStringList(l)}}; };
    if (what.isEmpty() || what == "status")
        return lines({QString("Keys: %1").arg(ready() ? "client ID saved; Soloist holds your key"
                                                : keyPending() ? "key waiting in memory for Soloist (cymtx spotify install)"
                                                               : "not yet (cymtx spotify setup <client id> --key-stdin)"),
                      QString("Soloist: %1").arg(installed() ? "downloaded" : "not yet (cymtx spotify install)"),
                      QString("Web API: %1").arg(signedIn() ? "signed in" : "not yet (cymtx spotify signin)"),
                      QString("Player: %1").arg(connected() ? "connected" : "not running (cymtx spotify connect)"),
                      m_error.isEmpty() ? m_note : m_error});
    if (what == "setup" && args.size() >= 3) {
        setup(args[1], args[2]);
        return lines({m_error.isEmpty() ? m_note : m_error});
    }
    if (what == "install") {
        install();
        return lines({"Downloading Soloist from Spotify; see: cymtx spotify status"});
    }
    if (what == "pair") {
        pair();
        return lines({m_note});
    }
    if (what == "signin") {
        QString link;
        QMetaObject::Connection c = connect(this, &Spotify::openLink, this, [&link](const QString &u) { link = u; });
        signIn();
        disconnect(c);
        return link.isEmpty() ? QJsonObject{{"ok", false}, {"error", m_error}}
                              : lines({"Open this in your browser to sign in:", link});
    }
    if (what == "connect") {
        connectPlayer();
        return lines({m_note});
    }
    if (what == "playlists") {
        QStringList out;
        int i = 0;
        for (const QVariant &v : std::as_const(m_playlists))
            out << QString("%1. %2").arg(++i).arg(v.toMap().value("title").toString());
        if (out.isEmpty())
            out << "No playlists loaded; sign in, then try again.";
        return lines(out);
    }
    if (what == "play" && args.size() >= 2) {
        bool ok = false;
        const int n = args[1].toInt(&ok);
        if (!ok || n < 1 || n > m_playlists.size())
            return {{"ok", false}, {"error", "play takes a playlist number from: cymtx spotify playlists"}};
        const QVariantMap p = m_playlists[n - 1].toMap();
        openPlaylist(p.value("id").toString(), p.value("title").toString());
        auto *once = new QMetaObject::Connection;
        *once = connect(this, &Spotify::tracksChanged, this, [this, once] {
            if (m_tracks.isEmpty())
                return;
            disconnect(*once);
            delete once;
            play(m_tracks, 0);
        });
        return lines({"Playing " + p.value("title").toString()});
    }
    if (what == "forget") {
        forget();
        return lines({m_note});
    }
    return {{"ok", false}, {"error", "spotify takes: status, setup <client id> --key-stdin, install, pair, signin, "
                                     "connect, playlists, play <playlist number>, forget"}};
}

void Spotify::save() {
    QDir().mkpath(QFileInfo(m_file).absolutePath());
    QSaveFile out(m_file);
    if (!out.open(QIODevice::WriteOnly))
        return;
    // Only you can read it: it holds your Spotify sign-in. Never the
    // Soloist key, which only Soloist keeps.
    out.setPermissions(QFile::ReadOwner | QFile::WriteOwner);
    out.write(QJsonDocument(QJsonObject{{"version", 2},
                                        {"clientId", m_clientId},
                                        {"keyStored", m_keyStored},
                                        {"refresh", m_refresh}})
                  .toJson(QJsonDocument::Compact));
    out.commit();
}

void Spotify::load() {
    QFile in(m_file);
    if (!in.open(QIODevice::ReadOnly) || in.size() > 65536)
        return;
    const QJsonObject o = QJsonDocument::fromJson(in.readAll()).object();
    m_clientId = o.value("clientId").toString().left(64);
    m_keyStored = o.value("keyStored").toBool();
    m_refresh = o.value("refresh").toString().left(2048);
    // A file from before this rule may hold a Soloist key: rewrite it
    // without one right away.
    if (o.contains("soloistKey"))
        save();
}
