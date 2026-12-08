#pragma once

#include <QDate>
#include <QJsonObject>
#include <QObject>
#include <QSet>
#include <QTimer>
#include <QVariantMap>
#include <vector>

#include "listens.h"

// Recap: your listening for a month, a quarter, a year or all time, worked
// out on this computer from the listening history (src/listens.h). Receipts
// first (minutes, plays, days, streak, the change from last time), then the
// story: top songs, artists, albums and genres, the first song, the peak
// day, the song on repeat, the hours you listen, artists heard for the first
// time, radio countries, podcasts, tempo, and a persona with its reason.
class Recap : public QObject {
    Q_OBJECT

public:
    explicit Recap(ListenLog *log, QObject *parent = nullptr);

    struct Period {
        QString kind;   // month, quarter, year, all
        QString key;    // 2026-11, 2026-Q4, 2026, all
        QString label;  // November 2026, Oct to Dec 2026, 2026, All time
        QDate from, to; // [from, to)
        bool complete = false;  // over, not "so far"
    };
    // `when` is a key, or empty for the period we are in now.
    static Period period(const QString &kind, const QString &when, const QDate &today);
    static Period before(const Period &p);
    static Period after(const Period &p);

    // A recap is shown from an hour of listening; less says "not enough yet".
    static constexpr int MinimumMinutes = 60;

    static QJsonObject compute(const std::vector<Listen> &listens, const Period &p,
                               const std::vector<Listen> &previous, const QSet<QString> &knownArtists,
                               bool historyBefore = true);

    // For the window and the phone: the recap as plain values, with the keys
    // of the periods before and after it (empty when there is none).
    Q_INVOKABLE QVariantMap get(const QString &kind, const QString &when = {});
    QJsonObject json(const QString &kind, const QString &when = {});
    // The period's top songs (up to 50) as files, for a playlist.
    Q_INVOKABLE QStringList topPaths(const QString &kind, const QString &when = {});
    // Where "Save as image" puts a recap: ~/Pictures/CymtX/recap-<key>.png
    // (a new name if that one exists).
    Q_INVOKABLE QString imagePath(const QString &key) const;
    Q_INVOKABLE void forget(const QString &key) { command({"forget", key}); }
    // `cymtx recap [month|quarter|year|all] [key] | pause | resume | forget <key|all>`.
    QJsonObject command(const QStringList &args);

    // For tests: what "today" is.
    void setToday(const QDate &today) { m_today = today; }

signals:
    // "Your November recap is ready", once per finished period.
    void ready(const QString &text);

private:
    QDate today() const { return m_today.isValid() ? m_today : QDate::currentDate(); }
    void announce();

    ListenLog *m_log;
    QDate m_today;
    QTimer m_check;
};
