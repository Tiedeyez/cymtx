#pragma once

#include <QHash>
#include <QObject>
#include <QStringList>
#include <QTimer>
#include <QVariantList>
#include "net.h"

class Player;
class Sources;

// Internet radio from the community directory at radio-browser.info: about
// 50,000 stations, searchable by name, genre (tag) and country, no account
// and no key. A station plays as the queue item radio:<uuid> through the
// relay, so its song titles show and CymtX's visuals, EQ and loudness apply.
//
// Network: GET requests to <server>.api.radio-browser.info (the server list
// comes from all.api.radio-browser.info), and the station's own stream and
// logo. When a station starts, CymtX tells the directory once
// (/json/url/<uuid>), which is how it ranks popular stations.
class Radio : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList stations READ stations NOTIFY stationsChanged)
    Q_PROPERTY(QVariantList favourites READ favourites NOTIFY favouritesChanged)
    Q_PROPERTY(QVariantList recent READ recent NOTIFY recentChanged)
    Q_PROPERTY(QVariantList tags READ tags NOTIFY filtersChanged)
    Q_PROPERTY(QVariantList countries READ countries NOTIFY filtersChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(QString error READ error NOTIFY busyChanged)
    Q_PROPERTY(QString query READ query NOTIFY stationsChanged)
    // Around the world: a well-loved station from a different country at
    // every stop, `travelMinutes` per stop (0: until you skip). It plays
    // through the queue (the next stop waits right after this one), so Next
    // anywhere (the window, the phone, media keys) moves on to a new country.
    Q_PROPERTY(bool traveling READ traveling NOTIFY travelChanged)
    Q_PROPERTY(QString travelPlace READ travelPlace NOTIFY travelChanged)
    Q_PROPERTY(int travelMinutes READ travelMinutes WRITE setTravelMinutes NOTIFY travelChanged)

public:
    Radio(Sources *sources, Player *player, const QString &stateDirectory = {}, QObject *parent = nullptr);
    ~Radio() override;

    QVariantList stations() const { return m_stations; }
    QVariantList favourites() const;
    QVariantList recent() const;
    QVariantList tags() const { return m_tags; }
    QVariantList countries() const { return m_countries; }
    bool busy() const { return m_busy; }
    QString error() const { return m_error; }
    QString query() const { return m_query; }
    bool traveling() const { return m_traveling; }
    // The country of the stop playing now ("Brazil"), empty when not travelling.
    QString travelPlace() const;
    int travelMinutes() const { return m_travelMinutes; }
    void setTravelMinutes(int minutes);
    // Countries recently visited, newest first (two-letter codes).
    QStringList visited() const { return m_visited; }
    // A country is skipped while it is among the last this many stops.
    static constexpr int TravelMemory = 15;

    // A station as the directory describes it, cleaned up: uuid, name, url,
    // favicon, tags, country, countrycode, codec, bitrate. Empty if the
    // entry is unusable (no uuid, no http(s) stream).
    static QVariantMap parseStation(const QJsonObject &o);
    static QString uri(const QString &uuid) { return QStringLiteral("radio:") + uuid; }
    // A station CymtX has seen (played, searched, saved), or empty.
    QVariantMap known(const QString &uuid) const { return m_known.value(uuid); }

    static constexpr int MaxResults = 80;
    static constexpr int MaxRecent = 20;
    static constexpr int MaxKnown = 2000;

    // `cymtx radio ...` in the running CymtX: play <uuid|station json>,
    // fav <uuid>, favourites, recent.
    QJsonObject command(const QStringList &args);
    // A station given as CymtX's own JSON (from `cymtx radio search --json`).
    static QVariantMap fromJson(const QJsonObject &o);
    static QString describe(const QVariantMap &station);

    // For tests: talk to this server instead of the public directory.
    void setEndpoint(const QString &base) { m_servers = {base}; m_serverIndex = 0; }

public slots:
    // Name text, plus an optional tag and two-letter country code.
    void search(const QString &text, const QString &tag = {}, const QString &countryCode = {});
    void loadPopular();
    void loadFilters();
    void play(const QVariantMap &station);
    void enqueue(const QVariantMap &station);
    void toggleFavourite(const QVariantMap &station);
    bool isFavourite(const QString &uuid) const { return m_favourites.contains(uuid); }
    // The cover id of a station's logo (fetched through net.h, not by QML).
    QString cover(const QVariantMap &station);
    void forgetRecent();
    void travel(bool on);

signals:
    void stationsChanged();
    void favouritesChanged();
    void recentChanged();
    void filtersChanged();
    void busyChanged();
    void travelChanged();

private:
    // Finds the next stop: a random country not visited lately, then one of
    // its 40 most-voted working stations.
    void nextStop(std::function<void(const QVariantMap &)> done, int tries = 0);
    void prepareNextStop();
    void arrived();
    void request(const QString &path, std::function<void(const QJsonDocument &)> done, bool search);
    void discover(std::function<void()> then);
    void know(const QVariantMap &station);
    void scheduleSave();
    void save();
    void load();
    QString base() const;

    Sources *m_sources;
    Player *m_player;
    QString m_file;
    QStringList m_servers;
    int m_serverIndex = 0;
    bool m_discovered = false;
    QVariantList m_stations, m_tags, m_countries;
    QStringList m_favourites;              // uuids, in the order added
    QStringList m_recent;                  // uuids, newest first
    QHash<QString, QVariantMap> m_known;   // uuid -> station
    QStringList m_knownOrder;
    bool m_busy = false;
    QString m_error, m_query;
    int m_generation = 0;
    QTimer m_saveTimer;
    bool m_traveling = false;
    int m_travelMinutes = 10;
    QVariantList m_world;      // {code, name}: countries with enough stations
    QStringList m_visited;     // country codes, newest first
    QString m_here, m_ahead;   // uuids: the stop playing, the one queued next
    QString m_settled;         // the stop whose arrival was handled
    QTimer m_stopTimer;
};
