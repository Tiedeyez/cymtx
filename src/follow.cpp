#include "follow.h"

#include <QCryptographicHash>
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusInterface>
#include <QDBusVariant>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QProcess>
#include <QRegularExpression>
#include <QUrl>
#include "capture.h"
#include "library.h"
#include "net.h"
#include "safety.h"

namespace {
const QString Prefix = QStringLiteral("org.mpris.MediaPlayer2.");
const QString Path = QStringLiteral("/org/mpris/MediaPlayer2");
const QString PlayerInterface = QStringLiteral("org.mpris.MediaPlayer2.Player");

QString clean(const QString &text) {
    QString t = text.simplified();
    t.remove(QRegularExpression(QStringLiteral("[\\x00-\\x1f\\x7f]")));
    return t.left(300);
}

// CymtX's own player, this one or another copy, is never followed.
bool isOurs(const QString &service) { return service.startsWith(Prefix + "cymtx"); }

qint64 parentPid(qint64 pid) {
    QFile f(QString("/proc/%1/stat").arg(pid));
    if (!f.open(QIODevice::ReadOnly))
        return 0;
    const QByteArray stat = f.read(4096);
    // pid (comm) state ppid ...; comm can hold spaces and parentheses.
    const int close = stat.lastIndexOf(')');
    const QList<QByteArray> rest = stat.mid(close + 2).split(' ');
    return rest.size() > 1 ? rest[1].toLongLong() : 0;
}

QString processName(qint64 pid) {
    QFile f(QString("/proc/%1/comm").arg(pid));
    return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.read(64)).trimmed() : QString();
}

QVariantMap unpack(const QVariant &v) {
    if (v.canConvert<QDBusArgument>())
        return qdbus_cast<QVariantMap>(v.value<QDBusArgument>());
    return v.toMap();
}
} // namespace

Follow::Follow(Player *player, QObject *parent) : QObject(parent), m_player(player) {
    m_poll.setInterval(500);
    connect(&m_poll, &QTimer::timeout, this, &Follow::poll);
    // The list of players stays fresh while CymtX runs, cheaply.
    m_listPoll.setInterval(3000);
    connect(&m_listPoll, &QTimer::timeout, this, &Follow::refresh);
    m_listPoll.start();
    if (m_player)
        connect(m_player, &Player::followEnded, this, &Follow::stop);
    QTimer::singleShot(0, this, &Follow::refresh);
}

Follow::~Follow() { stop(); }

QList<Follow::StreamNode> Follow::parseStreams(const QByteArray &pwDump) {
    QList<StreamNode> out;
    const QJsonArray all = QJsonDocument::fromJson(pwDump).array();
    // Native PipeWire apps keep their process on the client, not the node.
    QHash<qint64, QJsonObject> clients;
    for (const QJsonValue &v : all)
        if (v.toObject().value("type").toString() == "PipeWire:Interface:Client")
            clients.insert(qint64(v.toObject().value("id").toDouble()),
                           v.toObject().value("info").toObject().value("props").toObject());
    auto number = [](const QJsonValue &v) { return v.isDouble() ? qint64(v.toDouble()) : v.toString().toLongLong(); };
    for (const QJsonValue &v : all) {
        const QJsonObject info = v.toObject().value("info").toObject();
        const QJsonObject p = info.value("props").toObject();
        if (p.value("media.class").toString() != "Stream/Output/Audio")
            continue;
        StreamNode n;
        const QJsonValue serial = p.value("object.serial");
        n.serial = serial.isDouble() ? QString::number(qint64(serial.toDouble())) : serial.toString();
        const QJsonObject client = clients.value(number(p.value("client.id")));
        n.pid = number(p.value("application.process.id"));
        if (n.pid <= 0)
            n.pid = number(client.value("application.process.id"));
        n.binary = p.value("application.process.binary").toString(client.value("application.process.binary").toString());
        n.name = p.value("application.name").toString(client.value("application.name").toString());
        n.running = info.value("state").toString() == "running";
        // CymtX's own decks and its capture are never a target.
        if (n.binary == "cymtx" || n.name == "cymtx" || !Capture::validTarget(n.serial))
            continue;
        out << n;
    }
    return out;
}

QString Follow::pickStream(const QList<StreamNode> &streams, qint64 pid, const QString &binary, const QString &identity,
                           const std::function<qint64(qint64)> &parentOf) {
    auto descends = [&](qint64 child) {
        for (int depth = 0; child > 1 && depth < 8; ++depth) {
            if (child == pid)
                return true;
            child = parentOf(child);
        }
        return false;
    };
    QString best;
    for (int pass = 0; pass < 2; ++pass) {
        for (const StreamNode &n : streams) {
            const bool mine = (pid > 0 && n.pid > 0 && descends(n.pid)) ||
                              (pass == 1 && ((!binary.isEmpty() && n.binary.compare(binary, Qt::CaseInsensitive) == 0) ||
                                             (!identity.isEmpty() && n.name.compare(identity, Qt::CaseInsensitive) == 0)));
            if (!mine)
                continue;
            if (n.running)
                return n.serial;  // a tab that is playing beats a quiet one
            if (best.isEmpty())
                best = n.serial;
        }
        if (!best.isEmpty())
            return best;
    }
    return {};
}

void Follow::refresh() {
    QDBusConnectionInterface *bus = QDBusConnection::sessionBus().interface();
    if (!bus)
        return;
    QVariantList found;
    const QStringList names = bus->registeredServiceNames().value();
    for (const QString &service : names) {
        if (!service.startsWith(Prefix) || isOurs(service))
            continue;
        // Each app is asked its name once, not every few seconds.
        QString identity = m_identities.value(service);
        if (identity.isEmpty()) {
            // Properties.Get directly: QDBusInterface's property() needs
            // introspection data that many players don't give.
            QDBusMessage get = QDBusMessage::createMethodCall(service, Path, "org.freedesktop.DBus.Properties", "Get");
            get.setArguments({QStringLiteral("org.mpris.MediaPlayer2"), QStringLiteral("Identity")});
            const QDBusMessage reply = QDBusConnection::sessionBus().call(get, QDBus::Block, 300);
            if (reply.type() == QDBusMessage::ReplyMessage && !reply.arguments().isEmpty())
                identity = clean(reply.arguments().first().value<QDBusVariant>().variant().toString());
            if (identity.isEmpty())
                identity = clean(service.mid(Prefix.size()).section('.', 0, 0));
            m_identities.insert(service, identity);
        }
        found << QVariantMap{{"service", service}, {"identity", identity}};
    }
    // Only read what is playing on the players when the list is looked at:
    // titles come from the poll of the followed one.
    if (found != m_players) {
        m_players = found;
        emit playersChanged();
    }
    if (!m_service.isEmpty() && !names.contains(m_service)) {
        stop();  // the followed app quit
        if (m_player)
            emit m_player->message(tr("%1 closed, so CymtX stopped following it.").arg(m_identity));
    }
}

void Follow::start(const QString &service, bool everything) {
    if (service.isEmpty() && !everything)
        return;
    if (!service.isEmpty() && (!service.startsWith(Prefix) || isOurs(service)))
        return;
    stop();
    if (m_player) {
        m_player->pause();
        m_player->engine().setExternalTap(true);
    }
    m_service = service;
    m_everything = everything;
    m_identity = everything && service.isEmpty() ? tr("Everything playing") : QString();
    for (const QVariant &v : std::as_const(m_players))
        if (v.toMap().value("service").toString() == service)
            m_identity = v.toMap().value("identity").toString();
    m_pid = 0;
    if (!service.isEmpty())
        if (QDBusConnectionInterface *bus = QDBusConnection::sessionBus().interface())
            m_pid = bus->servicePid(service).value();
    m_binary = m_pid > 0 ? processName(m_pid) : QString();
    m_title = m_artist = m_album = m_cover = m_trackId = {};
    m_length = m_position = 0;
    m_playing = false;
    m_missing = 0;
    if (m_player)
        m_player->setExternal(this);
    emit changed();
    poll();
    m_poll.start();
}

void Follow::stop() {
    if (!active())
        return;
    m_poll.stop();
    m_capture.reset();
    m_service.clear();
    m_everything = false;
    m_identity.clear();
    if (m_hearing) {
        m_hearing = false;
        emit hearingChanged();
    }
    if (m_player) {
        m_player->setExternal(nullptr);
        m_player->engine().setExternalTap(false);
    }
    emit changed();
}

QString Follow::externalTitle() const {
    if (!m_title.isEmpty())
        return m_title;
    return m_identity.isEmpty() ? tr("Following") : m_identity;
}

double Follow::externalPosition() const {
    double at = m_position + (m_playing && m_since.isValid() ? m_since.elapsed() / 1000.0 : 0);
    return m_length > 0 ? std::min(at, m_length) : at;
}

void Follow::externalSeek(double seconds) {
    if (m_service.isEmpty())
        return;
    // Seek takes a relative offset in microseconds, which every player
    // supports (SetPosition needs the track's id, not always given).
    const qlonglong offset = qlonglong((seconds - externalPosition()) * 1e6);
    call("Seek", {QVariant::fromValue(offset)});
    m_position = seconds;
    m_since.restart();
    if (m_player)
        m_player->externalChanged(false);
}

void Follow::call(const QString &method, const QVariantList &args) {
    if (m_service.isEmpty())
        return;
    QDBusMessage message = QDBusMessage::createMethodCall(m_service, Path, PlayerInterface, method);
    message.setArguments(args);
    QDBusConnection::sessionBus().asyncCall(message, 1000);
    QTimer::singleShot(150, this, &Follow::poll);  // show the result quickly
}

void Follow::poll() {
    ensureCapture();
    if (m_service.isEmpty()) {
        if (m_player)
            m_player->externalChanged(false);
        return;
    }
    QDBusMessage message = QDBusMessage::createMethodCall(m_service, Path, "org.freedesktop.DBus.Properties", "GetAll");
    message.setArguments({PlayerInterface});
    auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(message, 800), this);
    const QString service = m_service;
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, service] {
        watcher->deleteLater();
        if (service != m_service)
            return;
        QDBusPendingReply<QVariantMap> reply = *watcher;
        if (reply.isError()) {
            if (++m_missing > 6)
                stop();
            return;
        }
        m_missing = 0;
        read(reply.value());
    });
}

void Follow::read(const QVariantMap &props) {
    const QVariantMap meta = unpack(props.value("Metadata"));
    const QString title = clean(meta.value("xesam:title").toString());
    QStringList artists = meta.value("xesam:artist").toStringList();
    const QString artist = clean(artists.join(", "));
    const QString album = clean(meta.value("xesam:album").toString());
    const QString trackId = meta.value("mpris:trackid").value<QDBusObjectPath>().path() + meta.value("mpris:trackid").toString();
    const double length = std::clamp(meta.value("mpris:length").toLongLong() / 1e6, 0.0, 48.0 * 3600);
    const bool playing = props.value("PlaybackStatus").toString() == "Playing";
    const bool track = title != m_title || artist != m_artist || trackId != m_trackId;
    if (track) {
        m_title = title;
        m_artist = artist;
        m_album = album;
        m_trackId = trackId;
        m_length = length;
        const QUrl art(meta.value("mpris:artUrl").toString());
        m_cover.clear();
        if (Net::allowedUrl(art) || art.isLocalFile()) {
            m_cover = "f" + QString::fromLatin1(QCryptographicHash::hash(art.toString().toUtf8(), QCryptographicHash::Sha1)
                                                    .toHex()
                                                    .left(24));
            Covers::addRemote(m_cover, art, {}, true);
        }
    }
    m_length = length > 0 ? length : m_length;
    m_playing = playing;
    if (props.contains("Position")) {
        m_position = std::max(0.0, props.value("Position").toLongLong() / 1e6);
        m_since.restart();
    }
    if (m_player)
        m_player->externalChanged(track);
}

void Follow::ensureCapture() {
    if (m_capture && !m_capture->ended()) {
        const bool hearing = m_capture->level() > 0.0005f;
        if (hearing != m_hearing) {
            m_hearing = hearing;
            emit hearingChanged();
        }
        return;
    }
    if (m_finding || !m_player)
        return;
    m_capture.reset();
    if (m_hearing) {
        m_hearing = false;
        emit hearingChanged();
    }
    if (m_everything) {
        // Everything an output plays: the default one's monitor.
        m_finding = true;
        auto *pactl = new QProcess(this);
        connect(pactl, &QProcess::finished, this, [this, pactl] {
            pactl->deleteLater();
            m_finding = false;
            const QString sink = QString::fromUtf8(pactl->readAllStandardOutput()).trimmed();
            if (active() && Capture::validTarget(sink))
                startCapture(sink, true);
        });
        pactl->start(Safety::systemTool("pactl"), {"get-default-sink"});
        return;
    }
    // The app's own stream appears once it plays; look again until it does.
    m_finding = true;
    auto *dump = new QProcess(this);
    connect(dump, &QProcess::finished, this, [this, dump] {
        dump->deleteLater();
        m_finding = false;
        if (!active() || m_everything)
            return;
        const QString serial = pickStream(parseStreams(dump->readAllStandardOutput().left(16 << 20)), m_pid, m_binary,
                                          m_identity, parentPid);
        if (!serial.isEmpty())
            startCapture(serial, false);
    });
    dump->start(Safety::systemTool("pw-dump"), {});
}

void Follow::startCapture(const QString &target, bool monitor) {
    if (!m_player)
        return;
    m_capture = std::make_unique<Capture>(&m_player->engine().tap(), target, monitor);
    m_capture->start();
}

QJsonObject Follow::command(const QStringList &args) {
    const QString what = args.value(0);
    if (what.isEmpty() || what == "list") {
        refresh();
        QJsonArray lines;
        int i = 0;
        for (const QVariant &v : std::as_const(m_players))
            lines.append(QString("%1. %2%3").arg(++i).arg(v.toMap().value("identity").toString(),
                                                         v.toMap().value("service").toString() == m_service ? "  (following)" : ""));
        if (lines.isEmpty())
            lines.append(QString("No other player is open. Start Spotify, or music in a browser, then try again."));
        if (m_everything && m_service.isEmpty())
            lines.append(QString("Following everything playing."));
        return {{"ok", true}, {"players", QJsonArray::fromVariantList(m_players)}, {"lines", lines}};
    }
    if (what == "stop") {
        stop();
        return {{"ok", true}, {"lines", QJsonArray{"Stopped following."}}};
    }
    if (what == "everything") {
        start({}, true);
        return {{"ok", true}, {"lines", QJsonArray{"Drawing everything playing."}}};
    }
    refresh();
    const bool all = args.contains("everything");
    const QString want = args.first();
    bool number = false;
    const int n = want.toInt(&number);
    QString service;
    if (number && n >= 1 && n <= m_players.size())
        service = m_players[n - 1].toMap().value("service").toString();
    else if (!number)
        for (const QVariant &v : std::as_const(m_players))
            if (v.toMap().value("identity").toString().contains(want, Qt::CaseInsensitive) ||
                v.toMap().value("service").toString().contains(want, Qt::CaseInsensitive))
                service = v.toMap().value("service").toString();
    if (service.isEmpty())
        return {{"ok", false}, {"error", "no such player; list them with: cymtx follow"}};
    start(service, all);
    return {{"ok", true}, {"lines", QJsonArray{"Following " + m_identity + (all ? " (drawing everything playing)" : "")}}};
}
