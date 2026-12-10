#include "sources.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QStandardPaths>
#include <algorithm>
#include "safety.h"

namespace {
Sources *current = nullptr;
constexpr qint64 MaxStateFile = 8 << 20;
}

Sources::Sources(const QString &stateDirectory, QObject *parent) : QObject(parent) {
    const QString state = stateDirectory.isEmpty()
                              ? QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation) + "/cymtx"
                              : stateDirectory;
    m_file = state + "/sources.json";
    m_saveTimer.setSingleShot(true);
    m_saveTimer.setInterval(1500);
    connect(&m_saveTimer, &QTimer::timeout, this, &Sources::save);
    load();
    if (!current)
        current = this;
    connect(Relay::instance(), &Relay::streamTitle, this, [this](const QString &uri, const QString &title) {
        if (m_liveTitles.value(uri) == title)
            return;
        m_liveTitles.insert(uri, title);
        emit liveTitleChanged(uri);
    });
}

Sources::~Sources() {
    if (m_saveTimer.isActive())
        save();
    if (current == this)
        current = nullptr;
}

Sources *Sources::instance() { return current; }

const QStringList &Sources::schemes() {
    static const QStringList list{"radio", "sub", "jf", "plex", "pod"};
    return list;
}

QString Sources::scheme(const QString &uri) {
    const int colon = uri.indexOf(':');
    return colon > 0 ? uri.left(colon) : QString();
}

bool Sources::isRemote(const QString &path) {
    if (path.isEmpty() || path.startsWith('/'))
        return false;
    return schemes().contains(scheme(path));
}

void Sources::setProvider(const QString &scheme, Provider provider) {
    m_providers.insert(scheme, std::move(provider));
    // Items restored from the last run get their covers now that the
    // provider (and any token a cover needs) is here.
    for (auto it = m_items.begin(); it != m_items.end(); ++it)
        if (Sources::scheme(it.key()) == scheme && !it->coverUrl.isEmpty())
            it->track.albumId = coverFor(it.key(), it->coverUrl);
}

void Sources::remember(const QString &uri, Track track, const QString &coverUrl, bool live) {
    if (!isRemote(uri))
        return;
    track.path = uri;
    // Text from a server or a feed is shown as plain text everywhere, and
    // kept to a sane length here.
    for (QString *field : {&track.title, &track.artist, &track.album, &track.albumArtist, &track.genre})
        *field = field->simplified().left(300);
    if (!coverUrl.isEmpty())
        track.albumId = coverFor(uri, coverUrl);
    track.search = (track.title + ' ' + track.artist + ' ' + track.album).toLower();
    Item &item = m_items[uri];
    item.track = track;
    item.coverUrl = coverUrl;
    item.live = live;
    item.seen = QDateTime::currentMSecsSinceEpoch();
    if (m_items.size() > MaxItems) {
        // Forget the items seen longest ago.
        QList<QPair<qint64, QString>> ages;
        for (auto it = m_items.cbegin(); it != m_items.cend(); ++it)
            ages.append({it->seen, it.key()});
        std::sort(ages.begin(), ages.end());
        for (int i = 0; i < int(m_items.size()) - MaxItems; ++i)
            m_items.remove(ages[i].second);
    }
    scheduleSave();
}

bool Sources::describe(const QString &uri, Track &out) const {
    const auto it = m_items.constFind(uri);
    if (it == m_items.constEnd())
        return false;
    out = it->track;
    if (it->live) {
        // "Artist - Title" from the stream, under the station's name.
        const QString now = m_liveTitles.value(uri);
        if (!now.isEmpty()) {
            const int dash = now.indexOf(QStringLiteral(" - "));
            out.album = it->track.title;
            if (dash > 0) {
                out.artist = now.left(dash).trimmed();
                out.title = now.mid(dash + 3).trimmed();
            } else {
                out.title = now;
            }
        }
    }
    return true;
}

bool Sources::live(const QString &uri) const {
    const auto it = m_items.constFind(uri);
    return it != m_items.constEnd() && it->live;
}

bool Sources::open(const QString &uri, StreamSpec &out, QString &error) {
    const auto provider = m_providers.constFind(scheme(uri));
    if (provider == m_providers.constEnd() || !provider->resolve) {
        error = tr("CymtX can't play this any more: its source isn't set up.");
        return false;
    }
    RelayTarget target;
    bool isLive = false;
    if (!provider->resolve(uri, target, isLive, error))
        return false;
    target.key = uri;
    target.icy = isLive;
    target.publicOnly = provider->publicOnly;
    const QString url = Relay::instance()->publish(target);
    if (url.isEmpty()) {
        error = tr("CymtX couldn't open its local relay for network audio.");
        return false;
    }
    out = StreamSpec{url, true, isLive};
    return true;
}

QString Sources::coverFor(const QString &uri, const QString &coverUrl) {
    if (coverUrl.isEmpty())
        return {};
    const QString id = "r" + QString::fromLatin1(
                                 QCryptographicHash::hash(coverUrl.toUtf8(), QCryptographicHash::Sha1).toHex().left(24));
    Net::Headers headers;
    QUrl fetch(coverUrl);
    bool publicOnly = false;
    const auto provider = m_providers.constFind(scheme(uri));
    if (provider != m_providers.constEnd()) {
        if (provider->coverHeaders)
            headers = provider->coverHeaders(uri);
        if (provider->signCover)
            fetch = provider->signCover(fetch);
        publicOnly = provider->publicOnly;
    }
    Covers::addRemote(id, fetch, headers, publicOnly);
    return id;
}

void Sources::scheduleSave() { m_saveTimer.start(); }

void Sources::save() {
    QJsonObject items;
    for (auto it = m_items.cbegin(); it != m_items.cend(); ++it) {
        const Track &t = it->track;
        QJsonObject o{{"title", t.title}, {"artist", t.artist}, {"album", t.album}, {"seen", it->seen}};
        if (t.duration > 0)
            o.insert("duration", t.duration);
        if (t.number > 0)
            o.insert("number", t.number);
        if (t.year > 0)
            o.insert("year", t.year);
        if (!t.genre.isEmpty())
            o.insert("genre", t.genre);
        if (!it->coverUrl.isEmpty())
            o.insert("cover", it->coverUrl);
        if (it->live)
            o.insert("live", true);
        items.insert(it.key(), o);
    }
    QDir().mkpath(QFileInfo(m_file).absolutePath());
    QSaveFile out(m_file);
    if (out.open(QIODevice::WriteOnly)) {
        out.write(QJsonDocument(QJsonObject{{"version", 1}, {"items", items}}).toJson(QJsonDocument::Compact));
        out.commit();
    }
}

void Sources::load() {
    QFile in(m_file);
    if (!in.open(QIODevice::ReadOnly) || in.size() > MaxStateFile)
        return;
    const QJsonObject items = QJsonDocument::fromJson(in.readAll()).object().value("items").toObject();
    for (auto it = items.begin(); it != items.end(); ++it) {
        if (!isRemote(it.key()))
            continue;
        const QJsonObject o = it.value().toObject();
        Item item;
        item.track.path = it.key();
        item.track.title = o.value("title").toString().left(300);
        item.track.artist = o.value("artist").toString().left(300);
        item.track.album = o.value("album").toString().left(300);
        item.track.genre = o.value("genre").toString().left(300);
        item.track.duration = std::max(0.0, o.value("duration").toDouble());
        item.track.number = o.value("number").toInt();
        item.track.year = o.value("year").toInt();
        item.coverUrl = o.value("cover").toString();
        item.live = o.value("live").toBool();
        item.seen = qint64(o.value("seen").toDouble());
        item.track.search = (item.track.title + ' ' + item.track.artist + ' ' + item.track.album).toLower();
        m_items.insert(it.key(), item);
    }
    // Covers are registered lazily: providers (and their tokens) aren't set
    // up yet at this point.
}
