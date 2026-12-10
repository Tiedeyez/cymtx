#include "radio.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QUrlQuery>
#include "player.h"
#include "sources.h"

namespace {
// Used when the directory's own server list can't be read.
const QStringList FallbackServers{"https://de1.api.radio-browser.info", "https://de2.api.radio-browser.info",
                                  "https://fi1.api.radio-browser.info"};
constexpr qint64 MaxAnswer = 4 << 20;
constexpr qint64 MaxStateFile = 4 << 20;

QString clean(const QString &text, int length = 200) {
    QString t = text.simplified();
    t.remove(QRegularExpression(QStringLiteral("[\\x00-\\x1f\\x7f]")));
    return t.left(length);
}
} // namespace

Radio::Radio(Sources *sources, Player *player, const QString &stateDirectory, QObject *parent)
    : QObject(parent), m_sources(sources), m_player(player) {
    const QString state = stateDirectory.isEmpty()
                              ? QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation) + "/cymtx"
                              : stateDirectory;
    m_file = state + "/radio.json";
    m_saveTimer.setSingleShot(true);
    m_saveTimer.setInterval(1000);
    connect(&m_saveTimer, &QTimer::timeout, this, &Radio::save);
    m_stopTimer.setSingleShot(true);
    connect(&m_stopTimer, &QTimer::timeout, this, [this] {
        if (m_traveling && m_player)
            m_player->next();  // on to the stop waiting in the queue
    });
    if (m_player)
        connect(m_player, &Player::currentChanged, this, &Radio::arrived);
    load();
    if (m_sources) {
        m_sources->setProvider("radio", {[this](const QString &uri, RelayTarget &target, bool &live, QString &error) {
                                            const QVariantMap station = m_known.value(uri.mid(6));
                                            const QUrl url(station.value("url").toString());
                                            if (!Net::allowedUrl(url)) {
                                                error = tr("CymtX doesn't know this station's address any more. Find it again under Radio.");
                                                return false;
                                            }
                                            target.url = url;
                                            live = true;
                                            return true;
                                        },
                                        {},
                                        {},
                                        true});
    }
}

Radio::~Radio() {
    if (m_saveTimer.isActive())
        save();
}

QVariantMap Radio::parseStation(const QJsonObject &o) {
    const QString uuid = o.value("stationuuid").toString();
    static const QRegularExpression uuidShape(QStringLiteral("^[0-9a-fA-F-]{8,64}$"));
    if (!uuidShape.match(uuid).hasMatch())
        return {};
    QUrl url(o.value("url_resolved").toString());
    if (!Net::allowedUrl(url))
        url = QUrl(o.value("url").toString());
    if (!Net::allowedUrl(url))
        return {};
    const QUrl favicon(o.value("favicon").toString());
    QStringList tags;
    for (const QString &tag : o.value("tags").toString().split(',', Qt::SkipEmptyParts)) {
        const QString t = clean(tag, 40);
        if (!t.isEmpty() && !tags.contains(t, Qt::CaseInsensitive))
            tags << t;
        if (tags.size() == 6)
            break;
    }
    QString countryCode = clean(o.value("countrycode").toString(), 2).toUpper();
    if (!QRegularExpression(QStringLiteral("^[A-Z]{2}$")).match(countryCode).hasMatch())
        countryCode.clear();
    return {
        {"uuid", uuid.toLower()},
        {"name", clean(o.value("name").toString()).isEmpty() ? QStringLiteral("?") : clean(o.value("name").toString())},
        {"url", url.toString()},
        {"favicon", Net::allowedUrl(favicon) ? favicon.toString() : QString()},
        {"tags", tags},
        {"country", clean(o.value("country").toString(), 80)},
        {"countrycode", countryCode},
        {"codec", clean(o.value("codec").toString(), 12)},
        {"bitrate", std::clamp(o.value("bitrate").toInt(), 0, 9999)},
    };
}

QString Radio::base() const { return m_servers.value(m_serverIndex, FallbackServers.first()); }

void Radio::discover(std::function<void()> then) {
    if (m_discovered) {
        then();
        return;
    }
    Net::Request r;
    r.url = QUrl("https://all.api.radio-browser.info/json/servers");
    r.maxBytes = 256 * 1024;
    r.timeoutMs = 8000;
    Net::fetch(r, this, [this, then](const Net::Reply &reply) {
        m_discovered = true;
        QStringList found;
        if (reply.ok())
            for (const QJsonValue &v : QJsonDocument::fromJson(reply.body).array()) {
                const QString name = v.toObject().value("name").toString().toLower();
                if (name.endsWith(".api.radio-browser.info") && !found.contains("https://" + name))
                    found << "https://" + name;
            }
        if (m_servers.isEmpty() || m_servers == FallbackServers) {
            m_servers = found.isEmpty() ? FallbackServers : found;
            // Spread the load across the directory's servers, as it asks.
            std::shuffle(m_servers.begin(), m_servers.end(), *QRandomGenerator::global());
            m_serverIndex = 0;
        }
        then();
    });
}

void Radio::request(const QString &path, std::function<void(const QJsonDocument &)> done, bool search) {
    // Only a search replaces an older search; lists of tags and countries
    // always arrive.
    const int generation = search ? m_generation : -1;
    auto attempt = std::make_shared<std::function<void(int)>>();
    *attempt = [this, path, done, generation, attempt](int tries) {
        Net::Request r;
        r.url = QUrl(base() + path);
        r.maxBytes = MaxAnswer;
        r.timeoutMs = 12000;
        Net::fetch(r, this, [this, done, generation, attempt, tries](const Net::Reply &reply) {
            if (generation >= 0 && generation != m_generation)
                return;  // a newer search replaced this one
            if (!reply.ok()) {
                if (tries + 1 < std::min<int>(3, m_servers.size())) {
                    m_serverIndex = (m_serverIndex + 1) % m_servers.size();
                    (*attempt)(tries + 1);
                    return;
                }
                if (generation >= 0) {
                    m_busy = false;
                    m_error = tr("The radio directory didn't answer: %1").arg(reply.error);
                    emit busyChanged();
                }
                return;
            }
            if (generation >= 0) {
                m_busy = false;
                m_error.clear();
                emit busyChanged();
            }
            done(QJsonDocument::fromJson(reply.body));
        });
    };
    if (m_servers.isEmpty() && !m_discovered) {
        discover([attempt] { (*attempt)(0); });
    } else {
        if (m_servers.isEmpty())
            m_servers = FallbackServers;
        (*attempt)(0);
    }
}

void Radio::search(const QString &text, const QString &tag, const QString &countryCode) {
    ++m_generation;
    m_query = clean(text, 100);
    m_busy = true;
    m_error.clear();
    emit busyChanged();
    QUrlQuery q;
    if (!m_query.isEmpty())
        q.addQueryItem("name", m_query);
    if (!tag.isEmpty())
        q.addQueryItem("tag", clean(tag, 40));
    if (QRegularExpression(QStringLiteral("^[A-Za-z]{2}$")).match(countryCode).hasMatch())
        q.addQueryItem("countrycode", countryCode.toUpper());
    q.addQueryItem("hidebroken", "true");
    q.addQueryItem("order", "clickcount");
    q.addQueryItem("reverse", "true");
    q.addQueryItem("limit", QString::number(MaxResults));
    request("/json/stations/search?" + q.toString(QUrl::FullyEncoded), [this](const QJsonDocument &doc) {
        QVariantList found;
        for (const QJsonValue &v : doc.array()) {
            const QVariantMap station = parseStation(v.toObject());
            if (!station.isEmpty())
                found << station;
            if (found.size() == MaxResults)
                break;
        }
        m_stations = found;
        emit stationsChanged();
    }, true);
}

void Radio::loadPopular() { search({}); }

void Radio::loadFilters() {
    if (!m_tags.isEmpty())
        return;
    request("/json/tags?order=stationcount&reverse=true&hidebroken=true&limit=40", [this](const QJsonDocument &doc) {
        QVariantList tags;
        for (const QJsonValue &v : doc.array()) {
            const QString name = clean(v.toObject().value("name").toString(), 40);
            if (!name.isEmpty())
                tags << QVariantMap{{"name", name}, {"count", v.toObject().value("stationcount").toInt()}};
        }
        m_tags = tags;
        emit filtersChanged();
        request("/json/countries?order=stationcount&reverse=true&hidebroken=true&limit=80",
                [this](const QJsonDocument &doc) {
                    QVariantList countries;
                    for (const QJsonValue &v : doc.array()) {
                        const QJsonObject o = v.toObject();
                        const QString code = o.value("iso_3166_1").toString().toUpper();
                        if (!QRegularExpression(QStringLiteral("^[A-Z]{2}$")).match(code).hasMatch())
                            continue;
                        countries << QVariantMap{{"code", code}, {"name", clean(o.value("name").toString(), 80)},
                                                 {"count", o.value("stationcount").toInt()}};
                    }
                    m_countries = countries;
                    emit filtersChanged();
                }, false);
    }, false);
}

void Radio::know(const QVariantMap &station) {
    const QString uuid = station.value("uuid").toString();
    if (uuid.isEmpty())
        return;
    m_known.insert(uuid, station);
    m_knownOrder.removeOne(uuid);
    m_knownOrder << uuid;
    while (m_knownOrder.size() > MaxKnown) {
        const QString old = m_knownOrder.takeFirst();
        if (!m_favourites.contains(old) && !m_recent.contains(old))
            m_known.remove(old);
    }
    if (m_sources) {
        Track t;
        t.title = station.value("name").toString();
        t.artist = station.value("country").toString();
        t.genre = station.value("tags").toStringList().join(", ");
        m_sources->remember(uri(uuid), t, station.value("favicon").toString(), true);
    }
    scheduleSave();
}

void Radio::play(const QVariantMap &station) {
    const QVariantMap s = station.contains("uuid") ? station : QVariantMap{};
    const QString uuid = s.value("uuid").toString();
    if (uuid.isEmpty())
        return;
    know(s);
    m_recent.removeAll(uuid);
    m_recent.prepend(uuid);
    while (m_recent.size() > MaxRecent)
        m_recent.removeLast();
    emit recentChanged();
    if (m_player)
        m_player->playPaths({uri(uuid)});
    // Count the listen in the directory, the way it asks clients to.
    Net::Request r;
    r.url = QUrl(base() + "/json/url/" + uuid);
    r.maxBytes = 64 * 1024;
    Net::fetch(r, this, [](const Net::Reply &) {});
}

void Radio::enqueue(const QVariantMap &station) {
    const QString uuid = station.value("uuid").toString();
    if (uuid.isEmpty())
        return;
    know(station);
    if (m_player)
        m_player->enqueue({uri(uuid)});
}

void Radio::toggleFavourite(const QVariantMap &station) {
    const QString uuid = station.value("uuid").toString();
    if (uuid.isEmpty())
        return;
    if (m_favourites.contains(uuid)) {
        m_favourites.removeAll(uuid);
    } else {
        know(station);
        m_favourites << uuid;
    }
    emit favouritesChanged();
    scheduleSave();
}

QString Radio::cover(const QVariantMap &station) {
    const QString favicon = station.value("favicon").toString();
    if (!m_sources || favicon.isEmpty())
        return {};
    return m_sources->coverFor(uri(station.value("uuid").toString()), favicon);
}

void Radio::forgetRecent() {
    m_recent.clear();
    emit recentChanged();
    scheduleSave();
}

QVariantList Radio::favourites() const {
    QVariantList out;
    for (const QString &uuid : m_favourites)
        if (m_known.contains(uuid))
            out << m_known.value(uuid);
    return out;
}

QVariantList Radio::recent() const {
    QVariantList out;
    for (const QString &uuid : m_recent)
        if (m_known.contains(uuid))
            out << m_known.value(uuid);
    return out;
}

void Radio::scheduleSave() { m_saveTimer.start(); }

void Radio::save() {
    QJsonArray known;
    for (const QString &uuid : std::as_const(m_knownOrder))
        known.append(QJsonObject::fromVariantMap(m_known.value(uuid)));
    const QJsonObject root{{"version", 1},
                           {"favourites", QJsonArray::fromStringList(m_favourites)},
                           {"recent", QJsonArray::fromStringList(m_recent)},
                           {"travelMinutes", m_travelMinutes},
                           {"stations", known}};
    QDir().mkpath(QFileInfo(m_file).absolutePath());
    QSaveFile out(m_file);
    if (out.open(QIODevice::WriteOnly)) {
        out.write(QJsonDocument(root).toJson(QJsonDocument::Compact));
        out.commit();
    }
}

QVariantMap Radio::fromJson(const QJsonObject &saved) {
    QJsonObject o = saved;
    o.insert("stationuuid", saved.value("uuid"));
    o.insert("url_resolved", saved.value("url"));
    o.insert("tags", QJsonValue(saved.value("tags").toVariant().toStringList().join(',')));
    return parseStation(o);
}

QString Radio::describe(const QVariantMap &s) {
    QStringList bits;
    if (!s.value("country").toString().isEmpty())
        bits << s.value("country").toString();
    if (!s.value("tags").toStringList().isEmpty())
        bits << s.value("tags").toStringList().mid(0, 3).join(", ");
    if (s.value("bitrate").toInt() > 0)
        bits << QString("%1 %2").arg(s.value("codec").toString()).arg(s.value("bitrate").toInt());
    return s.value("uuid").toString() + "  " + s.value("name").toString() +
           (bits.isEmpty() ? QString() : "  (" + bits.join(" · ") + ")");
}

QString Radio::travelPlace() const {
    return m_traveling ? m_known.value(m_here).value("country").toString() : QString();
}

void Radio::setTravelMinutes(int minutes) {
    minutes = std::clamp(minutes, 0, 240);
    if (minutes == m_travelMinutes)
        return;
    m_travelMinutes = minutes;
    if (m_traveling && !m_here.isEmpty()) {
        if (minutes > 0)
            m_stopTimer.start(minutes * 60 * 1000);
        else
            m_stopTimer.stop();
    }
    scheduleSave();
    emit travelChanged();
}

void Radio::travel(bool on) {
    if (on == m_traveling || !m_player)
        return;
    m_traveling = on;
    m_settled.clear();
    if (on) {
        m_here.clear();
        m_ahead.clear();
        nextStop([this](const QVariantMap &station) {
            if (!m_traveling)
                return;
            m_here = station.value("uuid").toString();
            play(station);  // arrived() runs when the player changes song
        });
    } else {
        m_stopTimer.stop();
        // The stop that was waiting goes; what plays now keeps playing.
        const int ahead = m_player->queuePaths().indexOf(uri(m_ahead), m_player->currentIndex() + 1);
        if (!m_ahead.isEmpty() && ahead > m_player->currentIndex())
            m_player->removeAt(ahead);
        m_here.clear();
        m_ahead.clear();
    }
    emit travelChanged();
}

void Radio::arrived() {
    if (!m_traveling || !m_player)
        return;
    const QString now = m_player->queuePaths().value(m_player->currentIndex());
    if (!m_ahead.isEmpty() && now == uri(m_ahead)) {
        m_here = m_ahead;
        m_ahead.clear();
    } else if (m_here.isEmpty() || now != uri(m_here)) {
        if (!m_here.isEmpty())
            travel(false);  // you chose something else: the trip ends
        return;
    }
    if (m_settled == m_here)
        return;  // still here: this stop is already under way
    m_settled = m_here;
    const QString code = m_known.value(m_here).value("countrycode").toString();
    if (!code.isEmpty()) {
        m_visited.removeAll(code);
        m_visited.prepend(code);
        while (m_visited.size() > TravelMemory)
            m_visited.removeLast();
    }
    if (m_travelMinutes > 0)
        m_stopTimer.start(m_travelMinutes * 60 * 1000);
    emit travelChanged();
    prepareNextStop();
}

void Radio::prepareNextStop() {
    nextStop([this](const QVariantMap &station) {
        if (!m_traveling || !m_ahead.isEmpty())
            return;
        m_ahead = station.value("uuid").toString();
        know(station);
        m_player->playNext({uri(m_ahead)});
    });
}

void Radio::nextStop(std::function<void(const QVariantMap &)> done, int tries) {
    if (tries >= 6)
        return;  // the directory isn't answering: stay where we are
    if (m_world.isEmpty()) {
        request("/json/countries?hidebroken=true", [this, done, tries](const QJsonDocument &doc) {
            for (const QJsonValue &v : doc.array()) {
                const QJsonObject o = v.toObject();
                const QString code = o.value("iso_3166_1").toString().toUpper();
                // Enough stations that a few of them are well loved.
                if (code.size() == 2 && o.value("stationcount").toInt() >= 10)
                    m_world << QVariantMap{{"code", code}, {"name", o.value("name").toString().left(80)}};
            }
            if (!m_world.isEmpty())
                nextStop(done, tries + 1);
        }, false);
        return;
    }
    // Somewhere not visited lately; failing that (a short list), anywhere
    // but here.
    const QString hereCode = m_known.value(m_here).value("countrycode").toString();
    QVariantList fresh, elsewhere;
    for (const QVariant &c : std::as_const(m_world)) {
        const QString code = c.toMap().value("code").toString();
        if (code == hereCode)
            continue;
        elsewhere << c;
        if (!m_visited.contains(code))
            fresh << c;
    }
    const QVariantList choices = !fresh.isEmpty() ? fresh : !elsewhere.isEmpty() ? elsewhere : m_world;
    const QString code = choices[QRandomGenerator::global()->bounded(int(choices.size()))].toMap().value("code").toString();
    request("/json/stations/bycountrycodeexact/" + code + "?hidebroken=true&order=votes&reverse=true&limit=40",
            [this, done, tries](const QJsonDocument &doc) {
                QVariantList stations;
                for (const QJsonValue &v : doc.array()) {
                    const QVariantMap s = parseStation(v.toObject());
                    if (!s.isEmpty() && s.value("uuid").toString() != m_here)
                        stations << s;
                }
                if (stations.isEmpty())
                    return nextStop(done, tries + 1);
                done(stations[QRandomGenerator::global()->bounded(int(stations.size()))].toMap());
            },
            false);
}

QJsonObject Radio::command(const QStringList &args) {
    const QString what = args.value(0);
    auto list = [](const QVariantList &stations, const QString &empty) {
        QJsonArray json;
        QJsonArray lines;
        for (const QVariant &v : stations) {
            json.append(QJsonObject::fromVariantMap(v.toMap()));
            lines.append(describe(v.toMap()));
        }
        if (lines.isEmpty())
            lines.append(empty);
        return QJsonObject{{"ok", true}, {"stations", json}, {"lines", lines}};
    };
    if (what == "travel") {
        const QString how = args.value(1);
        bool number = false;
        const int minutes = how.toInt(&number);
        if (how == "on" || how.isEmpty())
            travel(true);
        else if (how == "off")
            travel(false);
        else if (number)
            setTravelMinutes(minutes);
        else
            return {{"ok", false}, {"error", "radio travel takes: on, off, or minutes per stop (0 = until you skip)"}};
        const QString stop = m_travelMinutes > 0 ? QString("a new country every %1 min").arg(m_travelMinutes)
                                                 : QString("a new country when you skip");
        return {{"ok", true}, {"traveling", m_traveling}, {"place", travelPlace()}, {"minutes", m_travelMinutes},
                {"lines", QJsonArray{m_traveling ? QString("Around the world: on, %1%2").arg(stop,
                                                       travelPlace().isEmpty() ? QString() : ". Now in " + travelPlace())
                                                 : QString("Around the world: off (cymtx radio travel on)")}}};
    }
    if (what == "favourites" || what == "favorites")
        return list(favourites(), tr("No favourite stations yet."));
    if (what == "recent")
        return list(recent(), tr("No stations played yet."));
    if ((what == "play" || what == "queue" || what == "fav") && args.size() == 2) {
        QVariantMap station;
        if (args[1].startsWith('{'))
            station = fromJson(QJsonDocument::fromJson(args[1].toUtf8()).object());
        else
            station = m_known.value(args[1].toLower());
        if (station.isEmpty())
            return {{"ok", false}, {"error", "unknown station; find one with: cymtx radio search <words>"}};
        if (what == "play")
            play(station);
        else if (what == "queue")
            enqueue(station);
        else
            toggleFavourite(station);
        const QString line = what == "fav" ? (isFavourite(station.value("uuid").toString()) ? "Added to favourites: "
                                                                                              : "Removed from favourites: ")
                                           : what == "play" ? "Playing " : "Queued ";
        return {{"ok", true}, {"lines", QJsonArray{line + station.value("name").toString()}}};
    }
    return {{"ok", false}, {"error", "radio takes: search <words> [--tag t] [--country CC], tune <words>, "
                                     "play <uuid>, queue <uuid>, fav <uuid>, favourites, recent"}};
}

void Radio::load() {
    QFile in(m_file);
    if (!in.open(QIODevice::ReadOnly) || in.size() > MaxStateFile)
        return;
    const QJsonObject root = QJsonDocument::fromJson(in.readAll()).object();
    if (root.contains("travelMinutes"))
        m_travelMinutes = std::clamp(root.value("travelMinutes").toInt(10), 0, 240);
    for (const QJsonValue &v : root.value("stations").toArray()) {
        // Saved stations go through the same checks as fresh ones.
        QJsonObject o = v.toObject();
        o.insert("stationuuid", o.value("uuid"));
        o.insert("url_resolved", o.value("url"));
        o.insert("tags", QJsonValue(o.value("tags").toVariant().toStringList().join(',')));
        const QVariantMap station = parseStation(o);
        if (station.isEmpty())
            continue;
        m_known.insert(station.value("uuid").toString(), station);
        m_knownOrder << station.value("uuid").toString();
    }
    for (const QJsonValue &v : root.value("favourites").toArray())
        if (m_known.contains(v.toString()) && !m_favourites.contains(v.toString()))
            m_favourites << v.toString();
    for (const QJsonValue &v : root.value("recent").toArray())
        if (m_known.contains(v.toString()) && !m_recent.contains(v.toString()))
            m_recent << v.toString();
    // Restored stations describe themselves in the queue again.
    if (m_sources)
        for (const QString &uuid : std::as_const(m_knownOrder)) {
            const QVariantMap s = m_known.value(uuid);
            if (!m_sources->known(uri(uuid))) {
                Track t;
                t.title = s.value("name").toString();
                t.artist = s.value("country").toString();
                m_sources->remember(uri(uuid), t, s.value("favicon").toString(), true);
            }
        }
}
