#include "podcasts.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QUrlQuery>
#include <QXmlStreamReader>
#include <algorithm>
#include "player.h"
#include "sources.h"

namespace {
constexpr qint64 MaxStateFile = 32 << 20;
const QString ItunesNs = QStringLiteral("http://www.itunes.com/dtds/podcast-1.0.dtd");

QString hashed(const QString &text, int length) {
    return QString::fromLatin1(QCryptographicHash::hash(text.toUtf8(), QCryptographicHash::Sha1).toHex().left(length));
}

QString clean(const QString &text, int length = 300) {
    QString t = text.simplified();
    t.remove(QRegularExpression(QStringLiteral("[\\x00-\\x08\\x0b\\x0c\\x0e-\\x1f\\x7f]")));
    return t.left(length);
}

QString webUrl(const QString &text) {
    const QUrl url(text.trimmed());
    return Net::allowedUrl(url) ? url.toString() : QString();
}
} // namespace

Podcasts::Podcasts(Sources *sources, Player *player, const QString &stateDirectory, QObject *parent)
    : QObject(parent), m_sources(sources), m_player(player) {
    const QString state = stateDirectory.isEmpty()
                              ? QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation) + "/cymtx"
                              : stateDirectory;
    m_file = state + "/podcasts.json";
    m_saveTimer.setSingleShot(true);
    m_saveTimer.setInterval(3000);
    connect(&m_saveTimer, &QTimer::timeout, this, &Podcasts::save);
    load();
    if (m_sources) {
        m_sources->setProvider("pod", {[this](const QString &uri, RelayTarget &target, bool &live, QString &error) {
                                          const Episode *e = findEpisode(uri);
                                          if (!e || !Net::allowedUrl(QUrl(e->url))) {
                                              error = tr("This episode isn't in your podcasts any more.");
                                              return false;
                                          }
                                          target.url = QUrl(e->url);
                                          live = false;
                                          return true;
                                      },
                                      {},
                                      {},
                                      true});
        for (const Show &s : m_shows)
            for (const Episode &e : s.episodes)
                if (!m_sources->known(e.key))
                    remember(s, e);
    }
    if (m_player)
        connect(m_player, &Player::positionChanged, this, &Podcasts::track);
    // Shows not looked at for a few hours are refreshed a little after start,
    // then every few hours while CymtX runs.
    m_refreshTimer.setInterval(RefreshHours * 3600 * 1000);
    connect(&m_refreshTimer, &QTimer::timeout, this, [this] { refresh(false); });
    m_refreshTimer.start();
    QTimer::singleShot(15000, this, [this] { refresh(false); });
}

Podcasts::~Podcasts() {
    if (m_saveTimer.isActive())
        save();
}

QString Podcasts::showId(const QString &feed) { return hashed(feed, 12); }

qint64 Podcasts::parseDate(const QString &text) {
    // RFC 822 as feeds really write it: US zone names ("PST") that Qt's
    // parser refuses, and the odd ISO date.
    QString t = text.simplified();
    static const QList<QPair<QString, QString>> zones{{"UTC", "+0000"}, {"UT", "+0000"},  {"GMT", "+0000"},
                                                      {"Z", "+0000"},   {"EST", "-0500"}, {"EDT", "-0400"},
                                                      {"CST", "-0600"}, {"CDT", "-0500"}, {"MST", "-0700"},
                                                      {"MDT", "-0600"}, {"PST", "-0800"}, {"PDT", "-0700"}};
    for (const auto &[name, offset] : zones)
        if (t.endsWith(' ' + name)) {
            t = t.left(t.size() - name.size()) + offset;
            break;
        }
    QDateTime when = QDateTime::fromString(t, Qt::RFC2822Date);
    if (!when.isValid())
        when = QDateTime::fromString(text.trimmed(), Qt::ISODate);
    return when.isValid() ? when.toSecsSinceEpoch() : 0;
}

double Podcasts::parseDuration(const QString &text) {
    const QString t = text.trimmed();
    if (t.isEmpty())
        return 0;
    double total = 0;
    const QStringList parts = t.split(':');
    if (parts.size() > 3)
        return 0;
    for (const QString &p : parts) {
        bool ok = false;
        const double v = p.toDouble(&ok);
        if (!ok || v < 0)
            return 0;
        total = total * 60 + v;
    }
    return std::min(total, 48.0 * 3600);
}

QString Podcasts::plain(const QString &html, int length) {
    QString t = html.left(200000);
    t.replace(QRegularExpression(QStringLiteral("<\\s*(br|/p|/div|/li|/h\\d)\\b[^>]*>"),
                                 QRegularExpression::CaseInsensitiveOption),
              QStringLiteral("\n"));
    t.remove(QRegularExpression(QStringLiteral("<[^>]*>")));
    static const QList<QPair<QString, QString>> entities{{"&nbsp;", " "}, {"&lt;", "<"},    {"&gt;", ">"},
                                                         {"&quot;", "\""}, {"&#39;", "'"},  {"&apos;", "'"},
                                                         {"&rsquo;", "'"}, {"&lsquo;", "'"}, {"&ldquo;", "\""},
                                                         {"&rdquo;", "\""}, {"&hellip;", "..."}, {"&mdash;", "-"},
                                                         {"&ndash;", "-"}};
    for (const auto &[from, to] : entities)
        t.replace(from, to, Qt::CaseInsensitive);
    static const QRegularExpression numeric(QStringLiteral("&#(x?)([0-9a-fA-F]{1,6});"));
    QString out;
    qsizetype last = 0;
    auto it = numeric.globalMatch(t);
    while (it.hasNext()) {
        const auto m = it.next();
        out += t.mid(last, m.capturedStart() - last);
        bool ok = false;
        const uint code = m.captured(2).toUInt(&ok, m.captured(1).isEmpty() ? 10 : 16);
        if (ok && code >= 32 && code < 0x110000 && !(code >= 0xd800 && code < 0xe000))
            out += QString::fromUcs4(reinterpret_cast<const char32_t *>(&code), 1);
        last = m.capturedEnd();
    }
    out += t.mid(last);
    out.replace("&amp;", "&", Qt::CaseInsensitive);
    // Paragraphs kept, other runs of space folded.
    QStringList lines;
    for (const QString &line : out.split('\n')) {
        const QString l = clean(line, 2000);
        if (!l.isEmpty())
            lines << l;
    }
    return lines.join("\n\n").left(length);
}

bool Podcasts::parseFeed(const QByteArray &xml, const QUrl &feed, Show &out) {
    QXmlStreamReader r(xml);
    r.setEntityExpansionLimit(4096);
    out = Show{};
    out.feed = feed.toString();
    out.id = showId(out.feed);
    bool inChannel = false, inItem = false, inImage = false;
    Episode e;
    while (!r.atEnd()) {
        r.readNext();
        if (r.isStartElement()) {
            const QStringView name = r.name();
            const bool itunes = r.namespaceUri() == ItunesNs;
            if (name == u"channel" && !itunes) {
                inChannel = true;
            } else if (name == u"item" && inChannel) {
                inItem = true;
                e = Episode{};
            } else if (name == u"image" && !itunes && inChannel && !inItem) {
                inImage = true;
            } else if (inItem) {
                if (name == u"title" && !itunes && e.title.isEmpty())
                    e.title = clean(r.readElementText(QXmlStreamReader::SkipChildElements));
                else if (name == u"guid")
                    e.guid = clean(r.readElementText(QXmlStreamReader::SkipChildElements), 500);
                else if (name == u"enclosure") {
                    const QString type = r.attributes().value("type").toString().toLower();
                    if (!type.startsWith("video/"))
                        e.url = webUrl(r.attributes().value("url").toString());
                } else if (name == u"pubDate")
                    e.published = parseDate(r.readElementText(QXmlStreamReader::SkipChildElements));
                else if (name == u"duration" && itunes)
                    e.duration = parseDuration(r.readElementText(QXmlStreamReader::SkipChildElements));
                else if (name == u"image" && itunes)
                    e.image = webUrl(r.attributes().value("href").toString());
                else if ((name == u"summary" && itunes) || (name == u"description" && !itunes) ||
                         name == u"encoded") {
                    const QString text = r.readElementText(QXmlStreamReader::IncludeChildElements);
                    if (e.summary.isEmpty())
                        e.summary = plain(text);
                }
            } else if (inChannel) {
                if (inImage && name == u"url" && out.image.isEmpty())
                    out.image = webUrl(r.readElementText(QXmlStreamReader::SkipChildElements));
                else if (name == u"title" && !itunes && out.title.isEmpty())
                    out.title = clean(r.readElementText(QXmlStreamReader::SkipChildElements));
                else if (name == u"author" && itunes && out.author.isEmpty())
                    out.author = clean(r.readElementText(QXmlStreamReader::SkipChildElements));
                else if (name == u"image" && itunes)
                    out.image = webUrl(r.attributes().value("href").toString());
                else if (((name == u"summary" && itunes) || (name == u"description" && !itunes)) &&
                         out.summary.isEmpty())
                    out.summary = plain(r.readElementText(QXmlStreamReader::IncludeChildElements), 800);
            }
        } else if (r.isEndElement()) {
            const QStringView name = r.name();
            if (name == u"item" && inItem) {
                inItem = false;
                if (!e.url.isEmpty()) {
                    if (e.guid.isEmpty())
                        e.guid = e.url;
                    if (e.title.isEmpty())
                        e.title = QStringLiteral("?");
                    e.key = QStringLiteral("pod:%1:%2").arg(out.id, hashed(e.guid, 16));
                    // The same episode twice in a feed happens; keep the first.
                    if (std::none_of(out.episodes.begin(), out.episodes.end(),
                                     [&](const Episode &o) { return o.key == e.key; }))
                        out.episodes.push_back(e);
                }
                if (out.episodes.size() > size_t(MaxEpisodes) * 2)
                    break;
            } else if (name == u"image") {
                inImage = false;
            } else if (name == u"channel") {
                inChannel = false;
            }
        }
    }
    if (r.hasError() && out.title.isEmpty())
        return false;
    if (out.title.isEmpty())
        return false;
    std::stable_sort(out.episodes.begin(), out.episodes.end(),
                     [](const Episode &a, const Episode &b) { return a.published > b.published; });
    if (out.episodes.size() > size_t(MaxEpisodes))
        out.episodes.resize(MaxEpisodes);
    return true;
}

void Podcasts::setBusy(int delta) {
    const bool was = busy();
    m_busy = std::max(0, m_busy + delta);
    if (was != busy() || delta > 0)
        emit busyChanged();
}

void Podcasts::search(const QString &text) {
    const QString term = clean(text, 120);
    // A pasted feed address is a subscription, not a search.
    if (term.startsWith("http://", Qt::CaseInsensitive) || term.startsWith("https://", Qt::CaseInsensitive)) {
        subscribe(term);
        return;
    }
    const int generation = ++m_searchGeneration;
    if (term.isEmpty()) {
        m_results.clear();
        emit resultsChanged();
        return;
    }
    QUrlQuery q;
    q.addQueryItem("media", "podcast");
    q.addQueryItem("term", term);
    q.addQueryItem("limit", "30");
    Net::Request r;
    QUrl url(m_searchEndpoint);
    url.setQuery(q);
    r.url = url;
    r.maxBytes = 4 << 20;
    m_error.clear();
    setBusy(1);
    Net::fetch(r, this, [this, generation](const Net::Reply &reply) {
        setBusy(-1);
        if (generation != m_searchGeneration)
            return;
        if (!reply.ok()) {
            m_error = tr("The podcast search didn't answer: %1").arg(reply.error);
            emit busyChanged();
            return;
        }
        QVariantList found;
        for (const QJsonValue &v : QJsonDocument::fromJson(reply.body).object().value("results").toArray()) {
            const QJsonObject o = v.toObject();
            const QString feed = webUrl(o.value("feedUrl").toString());
            if (feed.isEmpty())
                continue;
            const QString image = webUrl(o.value("artworkUrl600").toString());
            found << QVariantMap{{"title", clean(o.value("collectionName").toString())},
                                 {"author", clean(o.value("artistName").toString())},
                                 {"genre", clean(o.value("primaryGenreName").toString(), 60)},
                                 {"count", std::max(0, o.value("trackCount").toInt())},
                                 {"feed", feed},
                                 {"image", image},
                                 {"cover", m_sources && !image.isEmpty() ? m_sources->coverFor("pod:" + showId(feed), image)
                                                                         : QString()}};
        }
        m_results = found;
        emit resultsChanged();
    });
}

bool Podcasts::subscribed(const QString &feed) const {
    return std::any_of(m_shows.begin(), m_shows.end(), [&](const Show &s) { return s.feed == feed; });
}

void Podcasts::subscribe(const QString &feed) {
    const QString url = webUrl(feed);
    if (url.isEmpty()) {
        emit message(tr("That isn't a podcast feed address."));
        return;
    }
    if (subscribed(url))
        return;
    if (int(m_shows.size()) >= MaxShows) {
        emit message(tr("That's %1 podcasts already; unsubscribe from one first.").arg(MaxShows));
        return;
    }
    fetchFeed(url, [this](bool ok) {
        if (!ok)
            emit message(tr("CymtX couldn't read that podcast's feed."));
    });
}

void Podcasts::fetchFeed(const QString &feed, std::function<void(bool)> done) {
    Net::Request r;
    r.url = QUrl(feed);
    r.maxBytes = MaxFeed;
    r.timeoutMs = 25000;
    r.publicOnly = true;
    setBusy(1);
    Net::fetch(r, this, [this, feed, done](const Net::Reply &reply) {
        setBusy(-1);
        Show show;
        const bool ok = reply.ok() && parseFeed(reply.body, QUrl(feed), show);
        if (ok) {
            show.refreshed = QDateTime::currentSecsSinceEpoch();
            adopt(std::move(show));
        }
        if (done)
            done(ok);
    });
}

void Podcasts::adopt(Show show) {
    for (const Episode &e : show.episodes)
        remember(show, e);
    auto it = std::find_if(m_shows.begin(), m_shows.end(), [&](const Show &s) { return s.feed == show.feed; });
    if (it != m_shows.end())
        *it = std::move(show);
    else
        m_shows.push_back(std::move(show));
    std::sort(m_shows.begin(), m_shows.end(),
              [](const Show &a, const Show &b) { return QString::localeAwareCompare(a.title, b.title) < 0; });
    emit showsChanged();
    scheduleSave();
}

void Podcasts::unsubscribe(const QString &id) {
    const auto it = std::find_if(m_shows.begin(), m_shows.end(), [&](const Show &s) { return s.id == id; });
    if (it == m_shows.end())
        return;
    for (const Episode &e : it->episodes) {
        m_positions.remove(e.key);
        m_played.remove(e.key);
    }
    m_shows.erase(it);
    emit showsChanged();
    scheduleSave();
}

void Podcasts::remember(const Show &show, const Episode &e) {
    if (!m_sources)
        return;
    Track t;
    t.title = e.title;
    t.artist = show.author.isEmpty() ? show.title : show.author;
    t.album = show.title;
    t.duration = e.duration;
    t.genre = QStringLiteral("Podcast");
    m_sources->remember(e.key, t, e.image.isEmpty() ? show.image : e.image);
}

const Podcasts::Episode *Podcasts::findEpisode(const QString &key, const Show **show) const {
    const QString id = key.section(':', 1, 1);
    for (const Show &s : m_shows) {
        if (s.id != id)
            continue;
        for (const Episode &e : s.episodes)
            if (e.key == key) {
                if (show)
                    *show = &s;
                return &e;
            }
    }
    return nullptr;
}

QVariantMap Podcasts::episodeMap(const Show &show, const Episode &e) const {
    const double heard = m_positions.value(e.key);
    return {{"key", e.key},
            {"title", e.title},
            {"show", show.title},
            {"showId", show.id},
            {"summary", e.summary},
            {"published", e.published > 0 ? QDateTime::fromSecsSinceEpoch(e.published) : QDateTime()},
            {"duration", e.duration},
            {"heard", heard},
            {"progress", e.duration > 0 ? std::min(1.0, heard / e.duration) : 0.0},
            {"played", m_played.contains(e.key)},
            {"cover", m_sources ? m_sources->coverFor(e.key, e.image.isEmpty() ? show.image : e.image) : QString()}};
}

QVariantList Podcasts::shows() const {
    QVariantList out;
    for (const Show &s : m_shows) {
        int unplayed = 0;
        for (const Episode &e : s.episodes)
            if (!m_played.contains(e.key))
                ++unplayed;
        out << QVariantMap{{"id", s.id},
                           {"feed", s.feed},
                           {"title", s.title},
                           {"author", s.author},
                           {"summary", s.summary},
                           {"count", int(s.episodes.size())},
                           {"unplayed", unplayed},
                           {"cover", m_sources && !s.image.isEmpty()
                                         ? m_sources->coverFor("pod:" + s.id, s.image)
                                         : QString()}};
    }
    return out;
}

QVariantMap Podcasts::show(const QString &id) const {
    for (const QVariant &v : shows())
        if (v.toMap().value("id").toString() == id)
            return v.toMap();
    return {};
}

QVariantList Podcasts::episodes(const QString &id) const {
    QVariantList out;
    for (const Show &s : m_shows)
        if (s.id == id)
            for (const Episode &e : s.episodes)
                out << episodeMap(s, e);
    return out;
}

QVariantList Podcasts::latest() const {
    std::vector<std::pair<const Show *, const Episode *>> all;
    for (const Show &s : m_shows)
        for (size_t i = 0; i < s.episodes.size() && i < 10; ++i)
            all.push_back({&s, &s.episodes[i]});
    std::sort(all.begin(), all.end(), [](const auto &a, const auto &b) { return a.second->published > b.second->published; });
    QVariantList out;
    for (size_t i = 0; i < all.size() && i < 40; ++i)
        out << episodeMap(*all[i].first, *all[i].second);
    return out;
}

void Podcasts::play(const QString &key) {
    const Show *show = nullptr;
    const Episode *e = findEpisode(key, &show);
    if (!e || !m_player)
        return;
    remember(*show, *e);
    // Pick up where it was left, unless it was finished.
    double at = m_positions.value(key);
    if (m_played.contains(key) || at < 10 || (e->duration > 0 && at > e->duration - 30))
        at = 0;
    m_player->playPaths({key}, 0, at);
}

void Podcasts::enqueue(const QString &key) {
    const Show *show = nullptr;
    const Episode *e = findEpisode(key, &show);
    if (!e || !m_player)
        return;
    remember(*show, *e);
    m_player->enqueue({key});
}

void Podcasts::markPlayed(const QString &key, bool played) {
    if (played)
        m_played.insert(key);
    else
        m_played.remove(key);
    if (!played)
        m_positions.remove(key);
    emit showsChanged();
    scheduleSave();
}

void Podcasts::track() {
    if (!m_player || !m_player->hasTrack())
        return;
    const QString key = m_player->currentPath();
    if (!key.startsWith("pod:"))
        return;
    const double at = m_player->position();
    const double length = m_player->duration();
    const double before = m_positions.value(key);
    if (std::abs(at - before) < 5)
        return;  // saved every five seconds of listening is plenty
    m_positions.insert(key, at);
    if (length > 60 && at > length - 30 && !m_played.contains(key)) {
        m_played.insert(key);
        emit showsChanged();
    }
    scheduleSave();
}

void Podcasts::refresh(bool force) {
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    for (const Show &s : m_shows)
        if (force || now - s.refreshed > RefreshHours * 3600)
            fetchFeed(s.feed);
}

QJsonObject Podcasts::command(const QStringList &args) {
    const QString what = args.value(0);
    auto showAt = [this](const QString &n) -> const Show * {
        bool ok = false;
        const int i = n.toInt(&ok);
        if (ok && i >= 1 && i <= int(m_shows.size()))
            return &m_shows[size_t(i - 1)];
        for (const Show &s : m_shows)
            if (s.id == n || s.title.contains(n, Qt::CaseInsensitive))
                return &s;
        return nullptr;
    };
    auto when = [](qint64 t) { return t > 0 ? QDateTime::fromSecsSinceEpoch(t).toString("yyyy-MM-dd") : QString("          "); };
    if (what == "shows" || what.isEmpty()) {
        QJsonArray lines;
        int i = 0;
        for (const QVariant &v : shows()) {
            const QVariantMap s = v.toMap();
            lines.append(QString("%1. %2  (%3 new of %4)").arg(++i).arg(s.value("title").toString())
                             .arg(s.value("unplayed").toInt()).arg(s.value("count").toInt()));
        }
        if (lines.isEmpty())
            lines.append(QString("No podcasts yet. Find one with: cymtx podcast search <words>"));
        return {{"ok", true}, {"shows", QJsonArray::fromVariantList(shows())}, {"lines", lines}};
    }
    if (what == "episodes" && args.size() >= 2) {
        const Show *s = showAt(args.mid(1).join(' '));
        if (!s)
            return {{"ok", false}, {"error", "no such show; list them with: cymtx podcast shows"}};
        QJsonArray lines;
        int i = 0;
        for (const Episode &e : s->episodes) {
            const int minutes = int(e.duration / 60);
            lines.append(QString("%1. %2  %3%4%5").arg(++i, 3).arg(when(e.published), e.title)
                             .arg(minutes > 0 ? QString("  (%1 min)").arg(minutes) : QString())
                             .arg(m_played.contains(e.key) ? "  [heard]" : ""));
            if (i == 50)
                break;
        }
        return {{"ok", true}, {"lines", lines}};
    }
    if (what == "play" && args.size() >= 2) {
        const Show *s = showAt(args[1]);
        if (!s || s->episodes.empty())
            return {{"ok", false}, {"error", "no such show; list them with: cymtx podcast shows"}};
        const Episode *e = nullptr;
        bool ok = false;
        const int n = args.value(2).toInt(&ok);
        if (ok && n >= 1 && n <= int(s->episodes.size()))
            e = &s->episodes[size_t(n - 1)];
        else
            for (const Episode &x : s->episodes)
                if (!m_played.contains(x.key)) {
                    e = &x;
                    break;
                }
        if (!e)
            e = &s->episodes.front();
        play(e->key);
        return {{"ok", true}, {"lines", QJsonArray{"Playing " + e->title + " (" + s->title + ")"}}};
    }
    if (what == "subscribe" && args.size() == 2) {
        if (webUrl(args[1]).isEmpty())
            return {{"ok", false}, {"error", "subscribe takes a feed address (http or https)"}};
        subscribe(args[1]);
        return {{"ok", true}, {"lines", QJsonArray{"Subscribing; it shows up once the feed is read."}}};
    }
    if (what == "unsubscribe" && args.size() >= 2) {
        const Show *s = showAt(args.mid(1).join(' '));
        if (!s)
            return {{"ok", false}, {"error", "no such show"}};
        const QString title = s->title;
        unsubscribe(s->id);
        return {{"ok", true}, {"lines", QJsonArray{"Unsubscribed from " + title}}};
    }
    if (what == "refresh") {
        refresh(true);
        return {{"ok", true}, {"lines", QJsonArray{"Refreshing every show."}}};
    }
    return {{"ok", false}, {"error", "podcast takes: search <words>, subscribe <feed url>, shows, episodes <show>, "
                                     "play <show> [episode], unsubscribe <show>, refresh"}};
}

void Podcasts::scheduleSave() { m_saveTimer.start(); }

void Podcasts::save() {
    QJsonArray shows;
    for (const Show &s : m_shows) {
        QJsonArray episodes;
        for (const Episode &e : s.episodes)
            episodes.append(QJsonObject{{"guid", e.guid},   {"title", e.title},         {"url", e.url},
                                        {"image", e.image}, {"summary", e.summary},     {"published", e.published},
                                        {"duration", e.duration}});
        shows.append(QJsonObject{{"feed", s.feed},       {"title", s.title},     {"author", s.author},
                                 {"image", s.image},     {"summary", s.summary}, {"refreshed", s.refreshed},
                                 {"episodes", episodes}});
    }
    QJsonObject positions;
    for (auto it = m_positions.cbegin(); it != m_positions.cend(); ++it)
        positions.insert(it.key(), std::round(it.value()));
    QJsonArray played;
    for (const QString &k : m_played)
        played.append(k);
    QDir().mkpath(QFileInfo(m_file).absolutePath());
    QSaveFile out(m_file);
    if (out.open(QIODevice::WriteOnly)) {
        out.write(QJsonDocument(QJsonObject{{"version", 1}, {"shows", shows}, {"positions", positions}, {"played", played}})
                      .toJson(QJsonDocument::Compact));
        out.commit();
    }
}

void Podcasts::load() {
    QFile in(m_file);
    if (!in.open(QIODevice::ReadOnly) || in.size() > MaxStateFile)
        return;
    const QJsonObject root = QJsonDocument::fromJson(in.readAll()).object();
    for (const QJsonValue &v : root.value("shows").toArray()) {
        const QJsonObject o = v.toObject();
        Show s;
        s.feed = webUrl(o.value("feed").toString());
        if (s.feed.isEmpty())
            continue;
        s.id = showId(s.feed);
        s.title = clean(o.value("title").toString());
        s.author = clean(o.value("author").toString());
        s.image = webUrl(o.value("image").toString());
        s.summary = o.value("summary").toString().left(800);
        s.refreshed = qint64(o.value("refreshed").toDouble());
        for (const QJsonValue &ev : o.value("episodes").toArray()) {
            const QJsonObject eo = ev.toObject();
            Episode e;
            e.url = webUrl(eo.value("url").toString());
            if (e.url.isEmpty())
                continue;
            e.guid = eo.value("guid").toString().left(500);
            e.title = clean(eo.value("title").toString());
            e.image = webUrl(eo.value("image").toString());
            e.summary = eo.value("summary").toString().left(1500);
            e.published = qint64(eo.value("published").toDouble());
            e.duration = std::clamp(eo.value("duration").toDouble(), 0.0, 48.0 * 3600);
            e.key = QStringLiteral("pod:%1:%2").arg(s.id, hashed(e.guid.isEmpty() ? e.url : e.guid, 16));
            s.episodes.push_back(e);
            if (int(s.episodes.size()) >= MaxEpisodes)
                break;
        }
        if (int(m_shows.size()) < MaxShows)
            m_shows.push_back(std::move(s));
    }
    const QJsonObject positions = root.value("positions").toObject();
    for (auto it = positions.begin(); it != positions.end(); ++it)
        if (it.key().startsWith("pod:"))
            m_positions.insert(it.key(), std::max(0.0, it.value().toDouble()));
    for (const QJsonValue &v : root.value("played").toArray())
        if (v.toString().startsWith("pod:"))
            m_played.insert(v.toString());
}
