#include "recap.h"

#include <QDateTime>
#include <QDir>
#include <QStandardPaths>
#include <QFile>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLocale>
#include <QRegularExpression>
#include <QSaveFile>
#include <algorithm>
#include <array>
#include <cmath>

namespace {

struct Tally {
    QString name, sub, cover, path;
    int plays = 0;
    qint64 seconds = 0;
};

bool isMusic(const Listen &l) { return l.kind == "song" || l.kind == "server"; }

// Most plays first, then most time, then name: the same order every time.
std::vector<Tally> ranked(const QHash<QString, Tally> &all, int count) {
    std::vector<Tally> v(all.begin(), all.end());
    std::sort(v.begin(), v.end(), [](const Tally &a, const Tally &b) {
        if (a.plays != b.plays)
            return a.plays > b.plays;
        if (a.seconds != b.seconds)
            return a.seconds > b.seconds;
        return a.name < b.name;
    });
    if (int(v.size()) > count)
        v.resize(size_t(count));
    return v;
}

QJsonArray toArray(const std::vector<Tally> &v, bool withPath = false) {
    QJsonArray out;
    for (const Tally &t : v) {
        QJsonObject o{{"name", t.name}, {"plays", t.plays}, {"minutes", int(t.seconds / 60)}};
        if (!t.sub.isEmpty())
            o.insert("sub", t.sub);
        if (!t.cover.isEmpty())
            o.insert("cover", t.cover);
        if (withPath)
            o.insert("path", t.path);
        out.append(o);
    }
    return out;
}

QDate dayOf(qint64 secs) { return QDateTime::fromSecsSinceEpoch(secs).date(); }

QString monthName(int m) { return QLocale().standaloneMonthName(m, QLocale::LongFormat); }

} // namespace

Recap::Recap(ListenLog *log, QObject *parent) : QObject(parent), m_log(log) {
    // A finished month, quarter or year is announced once, a little after
    // CymtX starts and then twice a day.
    m_check.setInterval(12 * 3600 * 1000);
    connect(&m_check, &QTimer::timeout, this, &Recap::announce);
    m_check.start();
    QTimer::singleShot(20000, this, &Recap::announce);
}

Recap::Period Recap::period(const QString &kind, const QString &when, const QDate &today) {
    Period p;
    p.kind = kind;
    if (kind == "all") {
        p.key = "all";
        p.label = tr("All time");
        p.from = QDate(2000, 1, 1);
        p.to = today.addDays(1);
        return p;
    }
    int year = today.year(), month = today.month();
    if (kind == "year") {
        if (!when.isEmpty())
            year = when.left(4).toInt();
        p.from = QDate(year, 1, 1);
        p.to = p.from.addYears(1);
        p.key = QString::number(year);
        p.label = QString::number(year);
    } else if (kind == "quarter") {
        int q = (month - 1) / 3 + 1;
        if (!when.isEmpty()) {
            year = when.left(4).toInt();
            q = std::clamp(when.mid(6, 1).toInt(), 1, 4);
        }
        p.from = QDate(year, (q - 1) * 3 + 1, 1);
        p.to = p.from.addMonths(3);
        p.key = QString("%1-Q%2").arg(year).arg(q);
        p.label = tr("%1 to %2 %3").arg(QLocale().standaloneMonthName(p.from.month(), QLocale::ShortFormat),
                                       QLocale().standaloneMonthName(p.to.addDays(-1).month(), QLocale::ShortFormat))
                      .arg(year);
    } else {
        p.kind = "month";
        if (!when.isEmpty()) {
            const QDate d = QDate::fromString(when.left(7) + "-01", "yyyy-MM-dd");
            if (d.isValid()) {
                year = d.year();
                month = d.month();
            }
        }
        p.from = QDate(year, month, 1);
        p.to = p.from.addMonths(1);
        p.key = p.from.toString("yyyy-MM");
        p.label = QString("%1 %2").arg(monthName(month)).arg(year);
    }
    if (!p.from.isValid()) {
        return period(kind, {}, today);
    }
    p.complete = p.to <= today;
    return p;
}

Recap::Period Recap::before(const Period &p) {
    const QDate inside = p.from.addDays(-1);
    if (p.kind == "all")
        return {};
    return period(p.kind, p.kind == "year" ? QString::number(inside.year())
                          : p.kind == "quarter" ? QString("%1-Q%2").arg(inside.year()).arg((inside.month() - 1) / 3 + 1)
                                                : inside.toString("yyyy-MM"),
                  QDate::currentDate().addYears(100));
}

Recap::Period Recap::after(const Period &p) {
    if (p.kind == "all")
        return {};
    const QDate inside = p.to;
    return period(p.kind, p.kind == "year" ? QString::number(inside.year())
                          : p.kind == "quarter" ? QString("%1-Q%2").arg(inside.year()).arg((inside.month() - 1) / 3 + 1)
                                                : inside.toString("yyyy-MM"),
                  QDate::currentDate().addYears(100));
}

QJsonObject Recap::compute(const std::vector<Listen> &listens, const Period &p, const std::vector<Listen> &previous,
                           const QSet<QString> &knownArtists, bool historyBefore) {
    qint64 seconds = 0, musicSeconds = 0, radioSeconds = 0, podcastSeconds = 0;
    int plays = 0;
    QHash<QString, Tally> songs, artists, albums, genres, stations, countries, shows;
    QHash<QDate, qint64> perDay;
    QHash<QDate, QHash<QString, int>> songPlaysPerDay;
    QHash<QString, Tally> newArtists;
    std::array<qint64, 24> clock{};
    double bpmWeighted = 0, bpmSeconds = 0;
    const Listen *intro = nullptr;

    for (const Listen &l : listens) {
        seconds += l.seconds;
        const QDateTime at = QDateTime::fromSecsSinceEpoch(l.start);
        perDay[at.date()] += l.seconds;
        clock[size_t(at.time().hour())] += l.seconds;
        if (isMusic(l)) {
            musicSeconds += l.seconds;
            if (!intro)
                intro = &l;
            const int counted = l.counted ? 1 : 0;
            plays += counted;
            Tally &s = songs[l.path];
            s.name = l.title;
            s.sub = l.artist;
            s.cover = l.cover;
            s.path = l.path;
            s.plays += counted;
            s.seconds += l.seconds;
            if (!l.artist.isEmpty()) {
                Tally &a = artists[l.artist.toLower()];
                if (a.name.isEmpty()) {
                    a.name = l.artist;
                    a.cover = l.cover;
                }
                a.plays += counted;
                a.seconds += l.seconds;
                // "New to you" needs something before to be new against.
                if (historyBefore && !knownArtists.contains(l.artist.toLower())) {
                    Tally &n = newArtists[l.artist.toLower()];
                    n.name = l.artist;
                    n.cover = l.cover;
                    n.plays += counted;
                    n.seconds += l.seconds;
                }
            }
            if (!l.album.isEmpty()) {
                Tally &al = albums[l.album.toLower() + '\n' + l.artist.toLower()];
                al.name = l.album;
                al.sub = l.artist;
                al.cover = l.cover;
                al.plays += counted;
                al.seconds += l.seconds;
            }
            const QString genre = l.genre.section(QRegularExpression("[;,/]"), 0, 0).trimmed();
            if (!genre.isEmpty()) {
                Tally &g = genres[genre.toLower()];
                if (g.name.isEmpty())
                    g.name = genre;
                g.plays += counted;
                g.seconds += l.seconds;
            }
            if (l.counted)
                ++songPlaysPerDay[at.date()][l.path];
            if (l.bpm > 0) {
                bpmWeighted += double(l.bpm) * l.seconds;
                bpmSeconds += l.seconds;
            }
        } else if (l.kind == "radio") {
            radioSeconds += l.seconds;
            Tally &st = stations[l.path];
            st.name = l.album.isEmpty() ? l.title : l.album;  // the station's name
            st.sub = l.country;
            st.cover = l.cover;
            st.plays += 1;
            st.seconds += l.seconds;
            if (!l.country.isEmpty()) {
                Tally &c = countries[l.country.toLower()];
                c.name = l.country;
                c.plays += 1;
                c.seconds += l.seconds;
            }
        } else if (l.kind == "podcast") {
            podcastSeconds += l.seconds;
            Tally &sh = shows[(l.album.isEmpty() ? l.artist : l.album).toLower()];
            sh.name = l.album.isEmpty() ? l.artist : l.album;
            sh.cover = l.cover;
            sh.plays += l.counted ? 1 : 0;
            sh.seconds += l.seconds;
        }
    }

    // Days and the longest run of days in a row.
    QList<QDate> days = perDay.keys();
    std::sort(days.begin(), days.end());
    int streak = 0, run = 0;
    QDate streakEnd;
    for (int i = 0; i < days.size(); ++i) {
        run = (i > 0 && days[i - 1].addDays(1) == days[i]) ? run + 1 : 1;
        if (run > streak) {
            streak = run;
            streakEnd = days[i];
        }
    }
    const int minutes = int(seconds / 60);
    QJsonObject out{{"kind", p.kind},
                    {"key", p.key},
                    {"label", p.label},
                    {"from", p.from.toString(Qt::ISODate)},
                    {"to", p.to.addDays(-1).toString(Qt::ISODate)},
                    {"complete", p.complete},
                    {"eligible", minutes >= MinimumMinutes},
                    {"minutes", minutes},
                    {"hours", int(std::round(seconds / 3600.0))},
                    {"plays", plays},
                    {"listens", int(listens.size())},
                    {"days", int(days.size())},
                    {"streak", streak}};
    if (streak > 1)
        out.insert("streakEnded", streakEnd.toString(Qt::ISODate));

    qint64 previousSeconds = 0;
    for (const Listen &l : previous)
        previousSeconds += l.seconds;
    if (previousSeconds > 0)
        out.insert("change", int(std::round(100.0 * (seconds - previousSeconds) / previousSeconds)));

    const std::vector<Tally> topSongs = ranked(songs, 50);
    out.insert("songs", toArray(std::vector<Tally>(topSongs.begin(), topSongs.begin() + std::min<size_t>(5, topSongs.size()))));
    out.insert("songPaths", [&] {
        QJsonArray a;
        for (const Tally &t : topSongs)
            a.append(t.path);
        return a;
    }());
    out.insert("artists", toArray(ranked(artists, 5)));
    out.insert("albums", toArray(ranked(albums, 5)));
    QJsonArray genreList;
    for (const Tally &g : ranked(genres, 5))
        if (musicSeconds > 0 && 100.0 * g.seconds / musicSeconds >= 0.5)  // a genre that rounds to 0% says nothing
            genreList.append(QJsonObject{{"name", g.name},
                                     {"share", musicSeconds > 0 ? int(std::round(100.0 * g.seconds / musicSeconds)) : 0}});
    out.insert("genres", genreList);
    out.insert("artistCount", int(artists.size()));
    out.insert("songCount", int(songs.size()));

    if (intro)
        out.insert("intro", QJsonObject{{"title", intro->title}, {"artist", intro->artist}, {"cover", intro->cover},
                                        {"date", dayOf(intro->start).toString(Qt::ISODate)}});
    // The day you listened most, and what you played most that day.
    if (!perDay.isEmpty()) {
        QDate peak = days.first();
        for (const QDate &d : days)
            if (perDay.value(d) > perDay.value(peak))
                peak = d;
        QJsonObject day{{"date", peak.toString(Qt::ISODate)}, {"minutes", int(perDay.value(peak) / 60)}};
        QString best;
        int bestPlays = 0;
        for (auto it = songPlaysPerDay.value(peak).cbegin(); it != songPlaysPerDay.value(peak).cend(); ++it)
            if (it.value() > bestPlays || (it.value() == bestPlays && it.key() < best)) {
                best = it.key();
                bestPlays = it.value();
            }
        if (!best.isEmpty())
            day.insert("song", QJsonObject{{"title", songs.value(best).name}, {"artist", songs.value(best).sub}});
        out.insert("peakDay", day);
    }
    // On repeat: the most plays of one song in a single day (three or more).
    {
        QString path;
        QDate when;
        int most = 0;
        for (auto d = songPlaysPerDay.cbegin(); d != songPlaysPerDay.cend(); ++d)
            for (auto s = d.value().cbegin(); s != d.value().cend(); ++s)
                if (s.value() > most || (s.value() == most && d.key() < when)) {
                    most = s.value();
                    path = s.key();
                    when = d.key();
                }
        if (most >= 3)
            out.insert("onRepeat", QJsonObject{{"title", songs.value(path).name}, {"artist", songs.value(path).sub},
                                               {"cover", songs.value(path).cover}, {"plays", most},
                                               {"date", when.toString(Qt::ISODate)}});
    }
    QJsonArray hours;
    for (qint64 s : clock)
        hours.append(int(s / 60));
    out.insert("clock", hours);
    if (historyBefore)
        out.insert("discoveries", QJsonObject{{"count", int(newArtists.size())}, {"artists", toArray(ranked(newArtists, 3))}});
    if (bpmSeconds > 0)
        out.insert("tempo", int(std::round(bpmWeighted / bpmSeconds)));
    out.insert("radio", QJsonObject{{"minutes", int(radioSeconds / 60)},
                                    {"stations", toArray(ranked(stations, 5))},
                                    {"countries", toArray(ranked(countries, 20))},
                                    {"countryCount", int(countries.size())}});
    out.insert("podcasts", QJsonObject{{"minutes", int(podcastSeconds / 60)}, {"shows", toArray(ranked(shows, 5))}});

    // A persona, and the reason for it, from the strongest trait.
    struct Trait {
        QString name, why;
        double strength;  // how far past its threshold, 1 = just there
    };
    std::vector<Trait> traits;
    auto share = [&](qint64 part, qint64 whole) { return whole > 0 ? double(part) / double(whole) : 0.0; };
    qint64 night = 0, morning = 0;
    for (int h = 0; h < 24; ++h) {
        if (h >= 22 || h < 4)
            night += clock[size_t(h)];
        if (h >= 5 && h < 9)
            morning += clock[size_t(h)];
    }
    if (countries.size() >= 5)
        traits.push_back({tr("Globetrotter"), tr("Your radio visited %n countries.", "", int(countries.size())),
                          countries.size() / 5.0});
    if (share(night, seconds) >= 0.35)
        traits.push_back({tr("Night Owl"), tr("%1% of your listening was after 10 pm.").arg(int(std::round(100 * share(night, seconds)))),
                          share(night, seconds) / 0.35});
    if (share(morning, seconds) >= 0.30)
        traits.push_back({tr("Early Bird"), tr("%1% of your listening was between 5 and 9 am.").arg(int(std::round(100 * share(morning, seconds)))),
                          share(morning, seconds) / 0.30});
    const std::vector<Tally> topArtist = ranked(artists, 1);
    if (!topArtist.empty() && plays >= 20 && share(topArtist[0].plays, plays) >= 0.25)
        traits.push_back({tr("Deep Diver"), tr("%1 was a quarter or more of your plays.").arg(topArtist[0].name),
                          share(topArtist[0].plays, plays) / 0.25});
    if (historyBefore && artists.size() >= 20 && share(newArtists.size(), artists.size()) >= 0.3)
        traits.push_back({tr("Explorer"), tr("%n artists were new to you.", "", int(newArtists.size())),
                          share(newArtists.size(), artists.size()) / 0.3});
    if (!topSongs.empty() && plays >= 20 && share(topSongs[0].plays, plays) >= 0.10)
        traits.push_back({tr("On Repeat"), tr("You played %1 %n times.", "", topSongs[0].plays).arg(topSongs[0].name),
                          share(topSongs[0].plays, plays) / 0.10});
    const int periodDays = int(std::max<qint64>(1, p.from.daysTo(std::min(p.to, QDate::currentDate().addDays(1)))));
    if (p.kind != "all" && periodDays >= 7 && streak >= 0.7 * periodDays)
        traits.push_back({tr("Steady Rotation"), tr("You listened %n days in a row.", "", streak), streak / (0.7 * periodDays)});
    std::sort(traits.begin(), traits.end(), [](const Trait &a, const Trait &b) { return a.strength > b.strength; });
    if (!traits.empty())
        out.insert("persona", QJsonObject{{"name", traits[0].name}, {"why", traits[0].why}});
    else
        out.insert("persona", QJsonObject{{"name", tr("All-Rounder")}, {"why", tr("A bit of everything, no one habit ahead of the rest.")}});
    return out;
}

QJsonObject Recap::json(const QString &kind, const QString &when) {
    const Period p = period(kind, when, today());
    QDate from = p.from;
    if (p.kind == "all") {
        const QDate first = m_log->firstMonth();
        from = first.isValid() ? first : today();
    }
    const std::vector<Listen> listens = m_log->read(from, p.to);
    std::vector<Listen> previous;
    const Period prev = before(p);
    QString previousLabel = prev.label;
    if (prev.from.isValid()) {
        // A period still running is set against the same stretch of the
        // last one, not all of it.
        QDate prevTo = prev.to;
        if (!p.complete) {
            prevTo = std::min(prev.to, prev.from.addDays(p.from.daysTo(today()) + 1));
            previousLabel = tr("the same days of %1").arg(prev.label);
        }
        previous = m_log->read(prev.from, prevTo);
    }
    const QStringList known = p.kind == "all" ? QStringList() : m_log->artistsBefore(from);
    const QDate firstEver = m_log->firstMonth();
    QJsonObject out = compute(listens, p, previous, QSet<QString>(known.begin(), known.end()),
                              p.kind != "all" && firstEver.isValid() && firstEver < from);
    // Where to go from here: only towards periods with something in them.
    const QDate first = m_log->firstMonth();
    if (prev.from.isValid() && first.isValid() && prev.to > first)
        out.insert("previous", prev.key);
    const Period next = after(p);
    if (next.from.isValid() && next.from <= today())
        out.insert("next", next.key);
    if (prev.from.isValid())
        out.insert("previousLabel", previousLabel);
    out.insert("paused", m_log->paused());
    return out;
}

QString Recap::imagePath(const QString &key) const {
    QString dir = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
    if (dir.isEmpty())
        dir = QDir::homePath();
    dir += "/CymtX";
    QDir().mkpath(dir);
    QString safe = key;
    safe.replace(QRegularExpression("[^A-Za-z0-9-]"), "");
    QString file = dir + "/recap-" + (safe.isEmpty() ? "now" : safe) + ".png";
    for (int i = 2; QFile::exists(file) && i < 1000; ++i)
        file = dir + QString("/recap-%1-%2.png").arg(safe).arg(i);
    return file;
}

QVariantMap Recap::get(const QString &kind, const QString &when) { return json(kind, when).toVariantMap(); }

QStringList Recap::topPaths(const QString &kind, const QString &when) {
    QStringList out;
    for (const QJsonValue &v : json(kind, when).value("songPaths").toArray())
        out << v.toString();
    return out;
}

void Recap::announce() {
    // Once per finished period that is worth a recap.
    const QString file = m_log->directory() + "/announced.json";
    QJsonObject seen;
    QFile in(file);
    if (in.open(QIODevice::ReadOnly) && in.size() < 4096)
        seen = QJsonDocument::fromJson(in.readAll()).object();
    in.close();
    bool changed = false;
    for (const QString kind : {"year", "quarter", "month"}) {
        const Period last = before(period(kind, {}, today()));
        if (seen.value(kind).toString() == last.key)
            continue;
        const QJsonObject r = compute(m_log->read(last.from, last.to), last, {}, {});
        seen.insert(kind, last.key);
        changed = true;
        if (r.value("eligible").toBool()) {
            emit ready(tr("Your %1 recap is ready: open Recap to see it.").arg(last.label));
            break;  // one note at a time; the smaller ones wait for the next check
        }
    }
    if (changed) {
        QSaveFile out(file);
        if (out.open(QIODevice::WriteOnly)) {
            out.write(QJsonDocument(seen).toJson(QJsonDocument::Compact));
            out.commit();
        }
    }
}

QJsonObject Recap::command(const QStringList &args) {
    const QString what = args.value(0, "month");
    if (what == "pause" || what == "resume") {
        m_log->setPaused(what == "pause");
        return {{"ok", true}, {"paused", m_log->paused()},
                {"lines", QJsonArray{m_log->paused() ? "Listening history paused: nothing is written down until `cymtx recap resume`."
                                                     : "Listening history on."}}};
    }
    if (what == "forget") {
        const QString key = args.value(1);
        if (key.isEmpty())
            return {{"ok", false}, {"error", "forget takes a month (2026-11), a quarter (2026-Q4), a year (2026) or all"}};
        Period p = key == "all"          ? period("all", {}, today())
                   : key.contains("-Q")  ? period("quarter", key, today())
                   : key.size() == 4     ? period("year", key, today())
                                         : period("month", key, today());
        if (p.kind == "all")
            p.from = QDate(1970, 1, 1);
        const int gone = m_log->forget(p.from, p.to);
        return {{"ok", true}, {"forgotten", gone}, {"lines", QJsonArray{QString("Forgot %1 month(s) of listening (%2).").arg(gone).arg(p.label)}}};
    }
    if (what != "month" && what != "quarter" && what != "year" && what != "all")
        return {{"ok", false}, {"error", "recap takes: month|quarter|year|all [key], pause, resume, forget <key|all>"}};
    QJsonObject r = json(what, args.value(1));
    r.remove("songPaths");
    QJsonArray lines;
    lines.append(QString("%1%2").arg(r.value("label").toString(), r.value("complete").toBool() ? "" : " (so far)"));
    if (!r.value("eligible").toBool())
        lines.append(QString("Not enough listening yet: %1 of %2 minutes.").arg(r.value("minutes").toInt()).arg(MinimumMinutes));
    lines.append(QString("%1 minutes, %2 plays, %3 days, longest streak %4 days%5")
                     .arg(r.value("minutes").toInt())
                     .arg(r.value("plays").toInt())
                     .arg(r.value("days").toInt())
                     .arg(r.value("streak").toInt())
                     .arg(r.contains("change") ? QString(", %1%2% on %3").arg(r.value("change").toInt() >= 0 ? "+" : "")
                                                     .arg(r.value("change").toInt()).arg(r.value("previousLabel").toString())
                                               : QString()));
    const QJsonObject persona = r.value("persona").toObject();
    lines.append(QString("Persona: %1. %2").arg(persona.value("name").toString(), persona.value("why").toString()));
    auto list = [&lines](const char *title, const QJsonArray &a) {
        if (a.isEmpty())
            return;
        lines.append(QString("%1:").arg(QLatin1String(title)));
        int i = 0;
        for (const QJsonValue &v : a) {
            const QJsonObject o = v.toObject();
            lines.append(QString("  %1. %2%3  (%4 plays, %5 min)")
                             .arg(++i)
                             .arg(o.value("name").toString(),
                                  o.value("sub").toString().isEmpty() ? QString() : " - " + o.value("sub").toString())
                             .arg(o.value("plays").toInt())
                             .arg(o.value("minutes").toInt()));
        }
    };
    list("Top songs", r.value("songs").toArray());
    list("Top artists", r.value("artists").toArray());
    list("Top albums", r.value("albums").toArray());
    list("Radio stations", r.value("radio").toObject().value("stations").toArray());
    list("Podcasts", r.value("podcasts").toObject().value("shows").toArray());
    r.insert("ok", true);
    r.insert("lines", lines);
    return r;
}
