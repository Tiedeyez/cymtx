#include "phoneremote.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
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
#include "player.h"
#include "safety.h"

namespace {
constexpr int MaxHeader = 8192;
constexpr int MaxBody = 4096;
constexpr qint64 PhoneAudioBacklog = 256 * 1000 / 8 * 10;  // ten seconds at 256 kbit/s

const char *Page = R"PAGE(<!doctype html>
<html lang="en"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1, viewport-fit=cover">
<meta name="theme-color" content="#0d0c10"><title>CymtX</title>
<style>
:root{color-scheme:dark;--bg:#0d0c10;--raised:#1a1820;--text:#ece8f2;--muted:#9a94a6;--accent:#c792ea}
*{box-sizing:border-box}body{margin:0;background:var(--bg);color:var(--text);font:16px/1.4 system-ui,sans-serif;
padding:env(safe-area-inset-top) 16px 24px}
.cover{width:100%;max-width:420px;aspect-ratio:1;display:block;margin:16px auto;border-radius:8px;background:var(--raised);object-fit:cover}
h1{font-size:22px;margin:4px 0 0}p{margin:2px 0;color:var(--muted)}
.bar{height:6px;background:var(--raised);border-radius:3px;margin:14px 0 4px;position:relative}
.fill{height:100%;background:var(--accent);border-radius:3px;width:0}
.times{display:flex;justify-content:space-between;color:var(--muted);font:13px ui-monospace,monospace}
.row{display:flex;gap:12px;justify-content:center;margin:16px 0}
button{background:var(--raised);color:var(--text);border:0;border-radius:10px;padding:14px 20px;font-size:18px;min-width:64px}
button.big{background:var(--accent);color:#14111a;min-width:96px}
.where{display:flex;gap:8px;margin:12px 0 4px}.where button{flex:1;font-size:15px;padding:10px}
.where button.on{background:var(--accent);color:#14111a}
button svg{width:26px;height:26px;fill:currentColor;display:block;margin:auto}
input[type=range]{width:100%;accent-color:var(--accent)}
li{list-style:none;padding:10px 4px;border-bottom:1px solid var(--raised)}ul{padding:0}li.now{color:var(--accent)}
.err{color:#ff8080}
</style></head><body>
<img class="cover" id="cover" alt="">
<h1 id="title">CymtX</h1><p id="artist"></p><p id="album"></p>
<div class="bar" id="bar"><div class="fill" id="fill"></div></div>
<div class="times"><span id="pos"></span><span id="len"></span></div>
<div class="row">
<button id="prev" aria-label="Previous"><svg viewBox="0 0 24 24"><path d="M6 6h2v12H6zm3.5 6l8.5 6V6z"/></svg></button>
<button class="big" id="toggle" aria-label="Play or pause"><svg viewBox="0 0 24 24"><path id="toggleIcon" d="M8 5v14l11-7z"/></svg></button>
<button id="next" aria-label="Next"><svg viewBox="0 0 24 24"><path d="M6 18l8.5-6L6 6v12zM16 6v12h2V6h-2z"/></svg></button>
</div>
<label>Volume<input type="range" min="0" max="100" id="vol"></label>
<div class="where" role="group" aria-label="Play on">
<button id="here">Play on this phone</button><button id="there">Play on the computer</button>
</div>
<p id="whereNote"></p>
<audio id="audio" preload="none"></audio>
<p class="err" id="err"></p>
<ul id="queue"></ul>
<script src="app.js"></script>
</body></html>
)PAGE";

const char *Script = R"JS(
// Everything shown is set with textContent: titles come from music files
// and the network, never markup.
const $ = id => document.getElementById(id);
const clock = s => { s = Math.max(0, Math.floor(s || 0)); return Math.floor(s / 60) + ":" + String(s % 60).padStart(2, "0"); };
let status = {}, coverKey = "", onPhone = false, userPaused = false, retry = 0;
const audio = $("audio");
// The phone plays CymtX's own mix as one endless MP3 stream; a fresh request
// each time starts at "now" instead of replaying what was buffered.
function listen() {
  userPaused = false;
  audio.src = "listen.mp3?" + Date.now();
  audio.play().catch(() => { $("whereNote").textContent = "Tap Play on this phone to start the sound."; });
}
function silence() { audio.pause(); audio.removeAttribute("src"); audio.load(); }
async function send(cmd, value) {
  try {
    await fetch("api/" + cmd, { method: "POST", headers: { "Content-Type": "application/json" }, body: JSON.stringify({ value }) });
    refresh();
  } catch (e) { $("err").textContent = "CymtX didn't answer."; }
}
async function refresh() {
  try {
    const r = await fetch("api/status", { cache: "no-store" });
    if (!r.ok) throw new Error(r.status);
    const d = await r.json();
    status = d.status || {};
    $("err").textContent = "";
    $("title").textContent = status.title || "Nothing playing";
    $("artist").textContent = status.artist || "";
    $("album").textContent = status.album || "";
    $("pos").textContent = clock(status.position);
    $("len").textContent = status.live ? "LIVE" : clock(status.duration);
    $("fill").style.width = status.duration > 0 ? Math.min(100, 100 * status.position / status.duration) + "%" : "0";
    onPhone = status.output === "phone";
    $("here").className = onPhone ? "on" : "";
    $("there").className = onPhone ? "" : "on";
    $("whereNote").textContent = onPhone && status.following ? "Spotify and the apps CymtX follows play on the computer only; the phone gets CymtX's own music." : onPhone ? "Playing on this phone, about two seconds behind the controls. Keep this page open; the lock screen controls work too." : "";
    if (!onPhone && audio.getAttribute("src")) silence();
    if ("mediaSession" in navigator && onPhone) {
      navigator.mediaSession.playbackState = status.playing ? "playing" : "paused";
    }
    $("toggleIcon").setAttribute("d", status.playing ? "M6 19h4V5H6v14zm8-14v14h4V5h-4z" : "M8 5v14l11-7z");
    if (document.activeElement !== $("vol")) $("vol").value = status.volume || 0;
    const key = (status.path || "") + (status.title || "");
    if (key !== coverKey) {
      coverKey = key;
      const art = "api/cover?" + Date.now();
      $("cover").src = art;
      if ("mediaSession" in navigator && "MediaMetadata" in window)
        navigator.mediaSession.metadata = new MediaMetadata({ title: status.title || "CymtX", artist: status.artist || "",
          album: status.album || "", artwork: [{ src: art, sizes: "512x512", type: "image/jpeg" }] });
    }
    const list = $("queue");
    list.replaceChildren(...(d.queue || []).map((q, i) => {
      const li = document.createElement("li");
      li.textContent = q.title + (q.artist ? " · " + q.artist : "");
      if (q.current) li.className = "now";
      li.onclick = () => send("play", q.index);
      return li;
    }));
  } catch (e) { $("err").textContent = "Can't reach CymtX."; }
}
$("toggle").onclick = () => {
  // Resuming on the phone after iOS stopped the sound (a call, Siri): the
  // stream has to start again from a tap.
  if (onPhone && audio.paused && !status.playing) listen();
  send("toggle");
};
$("here").onclick = () => { listen(); send("output", "phone"); };
$("there").onclick = () => { silence(); send("output", "computer"); };
// The stream dropped (Wi-Fi to cellular, the tailnet reconnecting): pick it up again.
const again = () => {
  if (!onPhone || userPaused || !audio.getAttribute("src")) return;
  clearTimeout(retry);
  retry = setTimeout(listen, 2000);
};
audio.onerror = again;
audio.onended = again;
if ("mediaSession" in navigator) {
  const ms = navigator.mediaSession;
  ms.setActionHandler("play", () => { listen(); send("resume"); });
  ms.setActionHandler("pause", () => { userPaused = true; audio.pause(); send("pause"); });
  ms.setActionHandler("nexttrack", () => send("next"));
  ms.setActionHandler("previoustrack", () => send("previous"));
}
$("next").onclick = () => send("next");
$("prev").onclick = () => send("previous");
$("vol").onchange = e => send("volume", Number(e.target.value));
$("bar").onclick = e => {
  if (!status.duration || status.live) return;
  const r = $("bar").getBoundingClientRect();
  send("seek", status.duration * (e.clientX - r.left) / r.width);
};
$("cover").onerror = () => { $("cover").removeAttribute("src"); };
refresh();
setInterval(refresh, 1000);
)JS";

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
    load();
    connect(&m_server, &QTcpServer::newConnection, this, [this] {
        while (QTcpSocket *s = m_server.nextPendingConnection())
            serve(s);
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
        for (QTcpSocket *s : QList<QTcpSocket *>(m_listeners))
            s->abort();
        if (m_shared)
            unshare();
    }
    m_enabled = on;
    if (m_audio)
        m_audio->setPhoneAvailable(on);
    save();
    emit changed();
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
                      "style-src 'unsafe-inline'; connect-src 'self'; frame-ancestors 'none'; base-uri 'none'\r\n"
                      "Connection: close\r\n\r\n";
    socket->write(head + body);
    socket->disconnectFromHost();
}

void PhoneRemote::serve(QTcpSocket *socket) {
    connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
    QTimer::singleShot(10000, socket, [socket] {
        if (!socket->property("listening").toBool())
            socket->abort();
    });
    connect(socket, &QTcpSocket::readyRead, this, [this, socket] {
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
        // Lock one: the token. Lock two: on the tailnet, it must be you.
        if (m_token.isEmpty() || !sameText(token, m_token))
            return answer(socket, 404, "text/plain", "not found\n");
        if (!login.isEmpty() && (m_owner.isEmpty() || login.compare(m_owner, Qt::CaseInsensitive) != 0))
            return answer(socket, 403, "text/plain", "not yours\n");
        if (method == "GET" && (rest.isEmpty() || rest == "index.html"))
            return answer(socket, 200, "text/html; charset=utf-8", Page);
        if (method == "GET" && rest == "app.js")
            return answer(socket, 200, "text/javascript; charset=utf-8", Script);
        if (method == "GET" && rest == "listen.mp3" && m_audio)
            return listen(socket);
        if (method == "GET" && rest == "api/cover") {
            const QString file = m_player ? Covers::ensure(m_player->shownAlbumId(), 512) : QString();
            QFile f(file);
            if (file.isEmpty() || !f.open(QIODevice::ReadOnly))
                return answer(socket, 404, "text/plain", "no cover\n");
            return answer(socket, 200, "image/jpeg", f.read(4 << 20));
        }
        int status = 200;
        const QJsonObject reply = handle(method, rest, body.left(length), status);
        answer(socket, status, "application/json", QJsonDocument(reply).toJson(QJsonDocument::Compact));
    });
}

QJsonObject PhoneRemote::handle(const QString &method, const QString &rest, const QByteArray &body, int &status) {
    if (!m_player) {
        status = 404;
        return {};
    }
    if (method == "GET" && rest == "api/status") {
        QJsonArray queue;
        if (!m_player->following()) {
            const QStringList &paths = m_player->queuePaths();
            const int from = std::max(0, m_player->currentIndex() - 5);
            for (int i = from; i < paths.size() && i < from + 40; ++i) {
                const Track t = m_player->library()->describe(paths[i]);
                queue.append(QJsonObject{{"index", i}, {"title", t.title}, {"artist", t.artist},
                                         {"current", i == m_player->currentIndex()}});
            }
        }
        QJsonObject s = m_player->status();
        s.remove("path");  // no file paths leave the computer
        s.remove("cover");
        s.remove("library");
        s.insert("output", m_audio && m_audio->onPhone() ? "phone" : "computer");
        return {{"status", s}, {"queue", queue}};
    }
    if (method != "POST" || !rest.startsWith("api/")) {
        status = method == "GET" ? 404 : 405;
        return {};
    }
    const QString cmd = rest.mid(4);
    const QJsonValue value = QJsonDocument::fromJson(body).object().value("value");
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
    else {
        status = 400;
        return {{"error", "unknown"}};
    }
    return {{"ok", true}};
}

void PhoneRemote::setAudio(AudioOutput *audio) {
    m_audio = audio;
    connect(audio, &AudioOutput::phoneChunk, this, &PhoneRemote::send);
    audio->setPhoneAvailable(m_enabled);
}

void PhoneRemote::listen(QTcpSocket *socket) {
    socket->setProperty("listening", true);
    // Endless, like an internet radio station: no length, ends when either
    // side closes. Only MP3 frames go out: no titles, no paths.
    socket->write("HTTP/1.1 200 OK\r\nContent-Type: audio/mpeg\r\nCache-Control: no-store\r\n"
                  "X-Content-Type-Options: nosniff\r\nReferrer-Policy: no-referrer\r\nConnection: close\r\n\r\n");
    // A reloaded page leaves its old stream behind for a while; keep a few.
    while (m_listeners.size() >= 4)
        m_listeners.takeFirst()->abort();
    m_listeners << socket;
    connect(socket, &QTcpSocket::disconnected, this, [this, socket] { m_listeners.removeAll(socket); });
}

void PhoneRemote::send(const QByteArray &mp3) {
    for (QTcpSocket *s : QList<QTcpSocket *>(m_listeners)) {
        // A phone that fell ten seconds behind (a dead connection the
        // system hasn't noticed yet) is let go rather than buffered forever.
        if (s->bytesToWrite() > (PhoneAudioBacklog))
            s->abort();
        else
            s->write(mp3);
    }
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
    const QString tool = Safety::systemTool("tailscale");
    if (tool.isEmpty()) {
        ts->deleteLater();
        return;
    }
    ts->start(tool, {"status", "--json"});
}

void PhoneRemote::share() {
    if (!m_enabled)
        setEnabled(true);
    const QString tool = Safety::systemTool("tailscale");
    if (tool.isEmpty() || !m_server.isListening()) {
        m_error = tr("Tailscale isn't installed, so the remote stays on this computer.");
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
    // Tailnet only, never Funnel; under /cymtx beside anything else served.
    serve->start(tool, {"serve", "--bg", "--set-path", "/cymtx", QString("http://127.0.0.1:%1").arg(m_server.serverPort())});
}

void PhoneRemote::unshare() {
    const QString tool = Safety::systemTool("tailscale");
    if (tool.isEmpty())
        return;
    auto *off = new QProcess(this);
    connect(off, &QProcess::finished, off, &QObject::deleteLater);
    off->start(tool, {"serve", "--bg", "--set-path", "/cymtx", "off"});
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
                                        {"port", int(m_savedPort)}})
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
}
