#pragma once

#include <QDateTime>
#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QSet>
#include <QTimer>
#include <QVariantList>
#include <vector>
#include "net.h"

class Player;
class Sources;

// Podcasts: shows found with Apple's public podcast search (no account, no
// key) or added by their feed address, refreshed from their RSS feeds.
// Episodes play as pod:<show>:<episode> through the relay, start where you
// left them, and count as heard near the end.
//
// Network: itunes.apple.com/search for searches, each subscribed show's own
// feed (when added, at most every few hours, or on Refresh), and the
// episode's audio and art from wherever the feed says.
class Podcasts : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList shows READ shows NOTIFY showsChanged)
    Q_PROPERTY(QVariantList latest READ latest NOTIFY showsChanged)
    Q_PROPERTY(QVariantList results READ results NOTIFY resultsChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(QString error READ error NOTIFY busyChanged)

public:
    struct Episode {
        QString guid, title, url, image, summary;
        qint64 published = 0;  // seconds since 1970
        double duration = 0;
        QString key;           // the pod:... queue item
    };
    struct Show {
        QString feed, title, author, image, summary, id;
        std::vector<Episode> episodes;  // newest first
        qint64 refreshed = 0;
    };

    Podcasts(Sources *sources, Player *player, const QString &stateDirectory = {}, QObject *parent = nullptr);
    ~Podcasts() override;

    QVariantList shows() const;
    QVariantList latest() const;
    QVariantList results() const { return m_results; }
    bool busy() const { return m_busy > 0; }
    QString error() const { return m_error; }

    // A feed's text as a show; false if it isn't RSS with at least a title.
    static bool parseFeed(const QByteArray &xml, const QUrl &feed, Show &out);
    // A feed's pubDate -> seconds since 1970 (0 when unreadable).
    static qint64 parseDate(const QString &text);
    // "1:02:03", "62:03", "3723" -> seconds.
    static double parseDuration(const QString &text);
    // HTML in show notes -> a few paragraphs of plain text.
    static QString plain(const QString &html, int length = 1500);
    static QString showId(const QString &feed);

    static constexpr int MaxEpisodes = 300;
    static constexpr int MaxShows = 200;
    static constexpr qint64 MaxFeed = 12 << 20;
    static constexpr int RefreshHours = 4;

    // For tests: search here instead of Apple.
    void setSearchEndpoint(const QString &url) { m_searchEndpoint = url; }

public slots:
    void search(const QString &text);
    // A feed address (from a search result, or pasted).
    void subscribe(const QString &feed);
    void unsubscribe(const QString &id);
    bool subscribed(const QString &feed) const;
    QVariantList episodes(const QString &id) const;
    QVariantMap show(const QString &id) const;
    void play(const QString &key);
    void enqueue(const QString &key);
    void markPlayed(const QString &key, bool played);
    void refresh(bool force = true);

public:
    // `cymtx podcast ...` in the running CymtX.
    QJsonObject command(const QStringList &args);

signals:
    void showsChanged();
    void resultsChanged();
    void busyChanged();
    void message(const QString &text);

private:
    void fetchFeed(const QString &feed, std::function<void(bool)> done = {});
    void adopt(Show show);
    QVariantMap episodeMap(const Show &show, const Episode &e) const;
    const Episode *findEpisode(const QString &key, const Show **show = nullptr) const;
    void remember(const Show &show, const Episode &e);
    void track();
    void setBusy(int delta);
    void scheduleSave();
    void save();
    void load();

    Sources *m_sources;
    Player *m_player;
    QString m_file;
    QString m_searchEndpoint = QStringLiteral("https://itunes.apple.com/search");
    std::vector<Show> m_shows;
    QHash<QString, double> m_positions;  // key -> seconds heard
    QSet<QString> m_played;
    QVariantList m_results;
    int m_busy = 0;
    int m_searchGeneration = 0;
    QString m_error;
    QTimer m_saveTimer, m_refreshTimer;
};
