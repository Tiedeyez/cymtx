#include "cli.h"
#include "radio.h"
#include "podcasts.h"
#include "servers.h"
#include <QEventLoop>
#include <QTimer>

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QSet>
#include <QTextStream>
#include <cmath>
#include <cstdio>

#include "analysis.h"
#include "doctor.h"
#include "library.h"
#include "remote.h"

namespace {

const char *Usage = R"(Usage: cymtx [open] [file or folder ...]
A music player for Omarchy: your library, mixed like a DJ would.

Window:
  open [paths]                 Open CymtX, playing the files or folders given

Control a running CymtX:
  status [--json]              What is playing
  play | pause | toggle        Start, pause, or flip between them
  next | previous              Skip forward or back
  seek <seconds|+N|-N>         Jump to a time, or by N seconds
  volume <0-100>               Set the volume
  add <paths...>               Add files or folders to the end of the queue
  playnext <paths...>          Play files or folders after the current song
  queue [--json]               List the queue
  clear                        Clear the queue (the current song stays)
  moment                       Save a moment at the current second
  blend|drift|shuffle|normalize <on|off>
  repeat <off|all|one>
  visual [next|previous|name]  Switch the visual: ring, bars, kaleidoscope, skyline,
                               phosphor, pulsar, waterfall, warp, aurora, turntable,
                               hologram, cymatics
  sleep <minutes|off>          Fade out and pause after N minutes
  lyrics [--json]              The current song's lyrics, the line being sung marked
  lyrics online <on|off>       Look lyrics up on lrclib.net (sends title, artist,
                               album and length of each song played)
  lyrics retry                 Look again, ignoring a cached miss
  lyrics offset <+N|-N|reset>  Show this song's lyrics N seconds earlier or later
  rescan                       Look for new music

Playlists (files in ~/.local/share/cymtx/playlists, readable by any player):
  playlist [list]              List playlists
  playlist show <name>         The songs in a playlist
  playlist new <name> [paths]  Make a playlist, with songs from files or folders
  playlist save <name>         Save the queue as a playlist
  playlist smart <name> [any] "<field> <op> <value>" ...
                               A playlist that fills itself from rules; all must
                               match unless "any". Fields: title artist album
                               genre folder year length plays bpm loudness added
                               played. Ops: contains notContains is isNot
                               startsWith greater less inLast notInLast never
  playlist add <name> <paths>  Add songs (ones already in it are skipped)
  playlist addcurrent <name>   Add the song playing
  playlist play|shuffle|queue <name>
  playlist suggest <name> [N]  Songs that would fit, by tempo, loudness and taste
  playlist rename <name> <new> | delete <name> | restore
  playlist import <file.m3u8> | export <name> <file.m3u8>

Library Doctor (needs no running CymtX; every write is logged and can be undone):
  doctor [--json]              What is wrong with the library's tags, by kind
  doctor list [kind] [--folder <dir>] [--limit N] [--json]
                               The findings, each with the file's tags, the
                               proposed fix if there is one, and how sure it is
  doctor fix [kind]            Write the fixes that are certain
  doctor set <file> <field> <value>
                               Write one tag. Fields: title artist album
                               albumartist comment tracknumber genre year
  doctor apply <answers.json>  Write many: [{"path":..,"field":..,"value":..}],
                               undone together
  doctor undo                  Take back the last fix, set or apply, whole

Sound:
  output [N|name|default|phone] List outputs, or play on one; phone = the phone remote
  mono on|off                  Both channels as one
  speed <0.5-2>                Playback speed; the pitch stays (1 is normal)

Internet radio (radio-browser.info):
  radio search <words> [--tag t] [--country CC]
                               Find stations (needs no running CymtX)
  radio tune <words>           Play the best match
  radio play|queue|fav <uuid>  A station from a search, favourites or recent
  radio favourites | recent    Your stations
  recap [month|quarter|year|all] [2026-11|2026-Q4|2026]
                               Your listening, worked out on this computer
  recap pause | resume         Stop or restart writing your listening history
  recap forget <period|all>    Delete the history for a period, or all of it
  radio travel [on|off|N]      Around the world: a new country every N min (0 = on skip)

Podcasts:
  podcast search <words>       Find shows (needs no running CymtX)
  podcast subscribe <feed>     Follow a show by its feed address
  podcast shows                Your shows, with how many are new
  podcast episodes <show>      A show's episodes (by number or name)
  podcast play <show> [N]      Play episode N, or the newest not yet heard;
                               an episode carries on where you left it
  podcast unsubscribe <show> | refresh

Your music server (Navidrome and other Subsonic servers, Jellyfin, Plex):
  server list                  The servers CymtX knows
  server add <navidrome|subsonic|jellyfin> <address> <user> --password-stdin
                               Sign in (the password is read from standard
                               input, so it isn't in your history)
  server add plex <address> --token-stdin
                               Plex with a token (or sign in on the Servers page)
  server albums <server> [words]
                               Newest albums, or a search (no running CymtX needed)
  server play <server> <album id> [shuffle]
  server remove <server>

Follow another app (Spotify, a browser, any MPRIS player):
  follow                       List the players that are open
  follow <N|name> [everything] Show and draw what it plays; play/next/seek
                               steer it. "everything" draws all that plays
  follow everything | stop

Spotify (needs Premium; Soloist, Spotify's own player, plays it):
  spotify status               What is set up and what is next
  spotify setup <client id> --key-stdin
                               Your Web API client ID, and your Soloist key
                               on standard input (both from Spotify for
                               Developers; redirect URI http://127.0.0.1:47853/callback)
  spotify install | pair | signin | connect
                               Download Soloist from Spotify, pair it with your
                               account, sign in to browse, start it
  spotify playlists | play <playlist number> | forget

Phone remote (loopback; on your tailnet only when shared):
  phone [status]               Whether it is on, and its links
  phone on | off               Serve it on this computer
  phone share | unshare        Put it on your tailnet (tailscale serve
                               /cymtx, never Funnel), or take it off
  phone rotate                 A new secret link; old ones stop working

Commands that need no running CymtX:
  scan [--json]                Scan the music folders and report what's there
  analyze <file> [--json]      Tempo, loudness and silent edges of a track
  skill [install]              Print the skill for coding agents, or install it

Options:
  -h, --help                   Show this help
  -v, --version                Show the version
)";

const char *Skill = R"(---
name: cymtx
description: |
  Control CymtX, the Omarchy music player, from the command line: what is
  playing, play/pause/skip, queue songs or folders, playlists (make, add to,
  smart rules, suggestions), set volume, Blend
  (beat-aware crossfades), Drift (keeps playing similar music from the
  library), moments, the sleep timer, live lyrics, track analysis
  (tempo, loudness), and the Library Doctor (find and fix wrong or missing
  tags: artist, title, album, track numbers), internet radio, podcasts,
  Navidrome/Jellyfin/Plex servers, following another app (Spotify, a
  browser) to show and steer what it plays, Spotify through Soloist, the
  output device, mono and playback speed, and Recap (listening stats for a
  month, quarter, year or all time). Use when asked to play, queue,
  pause or skip music, put on a radio station or a podcast, play from a
  music server, what song is on, what the words are, or to clean up, tag,
  organise or fix a music library.
---

# CymtX

CymtX must be running for control commands (`cymtx open` starts it). Every
command takes `--json`; it exits 0 on success and 1 with the error on stderr.

```sh
cymtx status --json              # {"playing":true,"title":..,"artist":..,"position":..}
cymtx add ~/Music/SomeAlbum      # folders are added in file-name order
cymtx playnext song.flac
cymtx open ~/Music/Album         # replace the queue and play
cymtx next ; cymtx pause ; cymtx seek +30 ; cymtx volume 60
cymtx queue --json
cymtx blend on ; cymtx drift on ; cymtx repeat all ; cymtx sleep 30
cymtx analyze track.mp3 --json   # {"bpm":..,"lufs":..,"start":..,"end":..}
cymtx scan --json                # library size, no window needed
cymtx radio search jazz --country US --json   # stations (no running CymtX needed)
cymtx radio tune smooth jazz     # play the best match; radio play <uuid> for one found
cymtx podcast search history --json ; cymtx podcast subscribe <feed url>
cymtx podcast shows ; cymtx podcast play 1      # newest episode not yet heard
cymtx server list ; cymtx server albums 1 [words] --json ; cymtx server play 1 <album id>
cymtx follow ; cymtx follow spotify ; cymtx follow stop
cymtx output ; cymtx output 2 ; cymtx speed 1.5 ; cymtx mono on
cymtx lyrics --json              # {"lyrics":{"status":"found","kind":"words","current":12,"lines":[..]}}
cymtx lyrics offset +0.3         # this song's lyrics 0.3 s earlier (saved per song)
cymtx playlist --json            # {"playlists":[{"id":..,"name":..,"count":..,"smart":..}]}
cymtx playlist new "Road Trip" ~/Music/Album   # make one (folders become their songs)
cymtx playlist addcurrent "Road Trip"          # add the song playing
cymtx playlist smart "Fast" "bpm greater 118" "played inLast 90"
cymtx playlist play "Road Trip" ; cymtx playlist suggest "Road Trip" 10
```

Playlists are .m3u8 files (smart ones .cymtx-smart JSON) in
~/.local/share/cymtx/playlists. Deleting moves the file to .trash there
(`cymtx playlist restore` brings the last one back).

Online lyrics (lrclib.net) is off unless the user turned it on; it sends the
title, artist, album and length of each song played. Don't switch it on
(`cymtx lyrics online on`) without the user asking.

## Fixing a library's tags

The Library Doctor finds wrong and missing tags and fixes what it can work
out from the tags, file names and folders. What it can't work out is left
for the person, or for you: you often know whose song a title is. It needs
no running CymtX, and never touches the network.

```sh
cymtx doctor --json                       # {"kinds":{"noartist":{"count":127,"certain":0},..}}
cymtx doctor fix                          # write every certain fix (safe to run first)
cymtx doctor list noartist --json         # what is left, with each file's tags
cymtx doctor list --folder ~/Music/Tape --json
cymtx doctor set song.mp3 artist "Drake"  # one tag
cymtx doctor apply answers.json           # many, undone together
cymtx doctor undo                         # take back the last fix, set or apply
```

Kinds: watermark labels numbered notitle noartist noalbum nonumber spelling
album albumartist case duplicate. A finding has `path`, `field`, `before`,
`after` (the Doctor's proposal, empty when it has none), `certain`, `why`
(where the proposal comes from) and `tags` (what the file says now).
answers.json is `[{"path": "/abs/song.mp3", "field": "artist", "value": "Drake"}]`;
fields are title, artist, album, albumartist, comment, tracknumber, genre,
year. An empty
value clears album, albumartist or comment.

How to work:
- Run `cymtx doctor fix` first, then read what is left a kind or a folder at
  a time. Proposals that aren't certain say why; check them against the
  file's name, its folder and its neighbours before accepting them.
- Answer only what you know: a song you recognise, a tape whose track list
  you can find. Leave the rest for the person and say which you left. A
  wrong tag is worse than a missing one.
- Before writing more than a handful of tags, tell the person what you are
  about to change and where. Afterwards say how many tags you wrote and that
  `cymtx doctor undo` (or U in CymtX's Library Doctor) takes them back.
- Only files in CymtX's music folders can be written. CymtX never deletes,
  moves or renames a music file; duplicates are only pointed out.

Music lives in ~/Music (more folders, one per line, in ~/.config/cymtx/folders).
CymtX changes a music file only through the Library Doctor: a fix someone
pressed in the window, or a `cymtx doctor` command. It never moves or deletes
one. State is in ~/.local/state/cymtx (the Doctor's undo log is doctor.json
there) and caches (covers, analysis, library index) in ~/.cache/cymtx.
)";

QTextStream &out() {
    static QTextStream s(stdout);
    return s;
}

QTextStream &err() {
    static QTextStream s(stderr);
    return s;
}

int fail(const QString &message, bool json) {
    if (json)
        out() << QJsonDocument(QJsonObject{{"ok", false}, {"error", message}}).toJson(QJsonDocument::Compact) << "\n";
    err() << "cymtx: " << message << "\n";
    out().flush();
    err().flush();
    return 1;
}

QString clock(double seconds) {
    const int s = int(std::max(0.0, seconds));
    return QString("%1:%2").arg(s / 60).arg(s % 60, 2, 10, QChar('0'));
}

void printStatus(const QJsonObject &s) {
    if (s.value("path").toString().isEmpty()) {
        out() << "Nothing is playing.\n";
        return;
    }
    out() << (s.value("playing").toBool() ? "Playing  " : "Paused   ") << s.value("title").toString();
    if (!s.value("artist").toString().isEmpty())
        out() << " - " << s.value("artist").toString();
    out() << "\n         " << clock(s.value("position").toDouble()) << " / " << clock(s.value("duration").toDouble())
          << "   volume " << s.value("volume").toInt() << "%";
    const QJsonObject a = s.value("analysis").toObject();
    if (a.value("bpm").toDouble() > 0)
        out() << "   " << a.value("bpm").toDouble() << " BPM";
    out() << "\n";
    const QJsonObject next = s.value("next").toObject();
    if (!next.isEmpty())
        out() << "Next     " << next.value("title").toString()
              << (next.value("artist").toString().isEmpty() ? QString() : " - " + next.value("artist").toString())
              << "\n";
}

int remote(const QString &command, const QStringList &args, bool json) {
    QJsonArray list;
    // Paths go over as absolute paths, since CymtX has its own cwd. Only for
    // the commands that take files: `cymtx visual cymtx` run from a folder that
    // holds something named "cymtx" must still mean the visual.
    static const QStringList takesFiles{"add", "open", "playnext", "grab"};
    for (const QString &a : args) {
        const QFileInfo info(a);
        // grab names a file that doesn't exist yet, so it is always made absolute.
        list.append(takesFiles.contains(command) && (info.exists() || command == "grab") ? info.absoluteFilePath() : a);
    }
    // `playlist`: the files after the subcommand and name, the file to
    // import, and the file to export to, go over absolute.
    if (command == "playlist" && !args.isEmpty()) {
        const QString sub = args.first();
        for (int i = 1; i < args.size(); ++i) {
            const QFileInfo info(args[i]);
            const bool file = (sub == "import" && i == 1) || (sub == "export" && i == 2) ||
                              ((sub == "new" || sub == "add") && i >= 2 && info.exists());
            if (file)
                list[i] = info.absoluteFilePath();
        }
    }
    QJsonObject reply;
    if (!Remote::send({{"cmd", command}, {"args", list}}, &reply, 3000))
        return fail("CymtX isn't running. Start it with `cymtx open`.", json);
    if (!reply.value("ok").toBool())
        return fail(reply.value("error").toString("the command failed"), json);
    if (json) {
        out() << QJsonDocument(reply).toJson(QJsonDocument::Compact) << "\n";
        return 0;
    }
    if (reply.contains("lines")) {
        for (const auto &line : reply.value("lines").toArray())
            out() << line.toString() << "\n";
        return 0;
    }
    if (command == "queue") {
        for (const auto &v : reply.value("queue").toArray()) {
            const QJsonObject o = v.toObject();
            out() << (o.value("current").toBool() ? "> " : "  ") << QString::number(o.value("index").toInt() + 1).rightJustified(3)
                  << "  " << o.value("title").toString()
                  << (o.value("artist").toString().isEmpty() ? QString() : " - " + o.value("artist").toString())
                  << (o.value("drift").toBool() ? "  (drift)" : "") << "\n";
        }
        return 0;
    }
    if (command == "playlist") {
        auto line = [](const QJsonObject &o) {
            return o.value("name").toString() + (o.value("smart").toBool() ? "  (smart)" : "") + "  " +
                   QString::number(o.value("count").toInt()) + (o.value("count").toInt() == 1 ? " song" : " songs");
        };
        auto printSongs = [](const QJsonArray &songs) {
            int n = 0;
            for (const auto &v : songs) {
                const QJsonObject o = v.toObject();
                out() << QString::number(++n).rightJustified(4) << "  " << o.value("title").toString()
                      << (o.value("artist").toString().isEmpty() ? QString() : " - " + o.value("artist").toString())
                      << (o.value("missing").toBool() ? "  (missing)" : "") << "\n";
            }
        };
        if (reply.contains("playlists")) {
            const QJsonArray all = reply.value("playlists").toArray();
            if (all.isEmpty())
                out() << "No playlists yet. Make one with: cymtx playlist new <name>\n";
            for (const auto &v : all)
                out() << (v.toObject().value("pinned").toBool() ? "* " : "  ") << line(v.toObject()) << "\n";
        } else if (reply.contains("deleted")) {
            out() << "Deleted. Bring it back with: cymtx playlist restore\n";
        } else if (reply.contains("file")) {
            out() << "Wrote " << reply.value("file").toString() << "\n";
        } else if (reply.contains("added")) {
            out() << "Added " << reply.value("added").toInt();
            if (reply.value("skipped").toInt() > 0)
                out() << " (" << reply.value("skipped").toInt() << " already in it)";
            out() << ". " << line(reply.value("playlist").toObject()) << "\n";
        } else if (reply.contains("songs") && !reply.contains("playlist")) {
            printSongs(reply.value("songs").toArray());
        } else if (reply.contains("playlist")) {
            out() << line(reply.value("playlist").toObject()) << "\n";
            printSongs(reply.value("songs").toArray());
        } else if (reply.contains("status")) {
            printStatus(reply.value("status").toObject());
        }
        return 0;
    }
    if (command == "visual") {
        out() << "Visual: " << reply.value("visual").toString() << "\n";
        return 0;
    }
    if (command == "lyrics") {
        const QJsonObject l = reply.value("lyrics").toObject();
        const QString status = l.value("status").toString();
        const QString kind = l.value("kind").toString();
        if (status == "offline") {
            out() << "No lyrics on this computer for this song. Turn on lookups with: cymtx lyrics online on\n";
            return 0;
        }
        if (status != "found") {
            out() << (status == "searching" ? "Looking for lyrics..." : status == "not-found" ? "No lyrics found."
                      : status == "failed" ? "Couldn't reach lrclib.net." : "Nothing playing.") << "\n";
            return 0;
        }
        if (kind == "instrumental") {
            out() << "Instrumental.\n";
            return 0;
        }
        const int current = l.value("current").toInt();
        const QJsonArray lines = l.value("lines").toArray();
        for (int i = 0; i < lines.size(); ++i) {
            const QJsonObject line = lines[i].toObject();
            QString stamp = "     ";
            if (line.contains("start")) {
                const int s = int(line.value("start").toDouble());
                stamp = QString("%1:%2").arg(s / 60).arg(s % 60, 2, 10, QChar('0'));
            }
            out() << (i == current ? "> " : "  ") << stamp.rightJustified(6) << "  " << line.value("text").toString() << "\n";
        }
        out() << "\n" << (kind == "words" ? "Timed word by word" : kind == "synced" ? "Timed line by line" : "Not timed")
              << " · from " << l.value("source").toString() << "\n";
        return 0;
    }
    if (reply.contains("status"))
        printStatus(reply.value("status").toObject());
    return 0;
}

int scan(bool json) {
    const QStringList folders = Library::defaultFolders();
    std::vector<Track> tracks;
    for (Track &t : Library::scanFolders(folders, {}))
        if (t.duration <= 0 || t.duration >= Library::MinimumSeconds)
            tracks.push_back(std::move(t));
    const std::vector<Album> albums = Library::buildAlbums(tracks);
    double total = 0;
    for (const Track &t : tracks)
        total += t.duration;
    if (json) {
        out() << QJsonDocument(QJsonObject{{"ok", true},
                                           {"folders", QJsonArray::fromStringList(folders)},
                                           {"tracks", int(tracks.size())},
                                           {"albums", int(albums.size())},
                                           {"hours", std::round(total / 360) / 10}})
                     .toJson(QJsonDocument::Compact)
              << "\n";
        return 0;
    }
    out() << tracks.size() << " tracks in " << albums.size() << " albums, " << std::round(total / 360) / 10
          << " hours, in " << folders.join(", ") << "\n";
    return 0;
}

int analyze(const QStringList &args, bool json) {
    if (args.size() != 1)
        return fail("usage: cymtx analyze <file> [--json]", json);
    if (!QFileInfo(args.first()).isFile())
        return fail(QString("%1: no such file").arg(args.first()), json);
    QString error;
    const TrackAnalysis a = Analysis::analyzeFile(args.first(), &error);
    if (!a.valid)
        return fail(QString("%1: %2").arg(args.first(), error), json);
    if (json) {
        QJsonObject o = a.toJson();
        o.insert("ok", true);
        out() << QJsonDocument(o).toJson(QJsonDocument::Compact) << "\n";
        return 0;
    }
    out() << "Tempo     " << (a.bpm > 0 ? QString("%1 BPM").arg(a.bpm) : QString("no steady beat")) << "\n"
          << "Loudness  " << QString::number(a.loudness, 'f', 1) << " LUFS\n"
          << "Music     " << clock(a.audibleStart) << " to " << clock(a.audibleEnd) << "\n";
    return 0;
}

// `cymtx doctor ...`: the Library Doctor without a window, for the terminal
// and for agents. The same checks, the same guarded writes and the same
// undo log as the Doctor page.
int doctor(QStringList args, bool json) {
    const QString sub = args.isEmpty() ? QString("summary") : args.takeFirst();
    QString folder;
    int limit = -1;
    for (int i = 0; i < args.size();) {
        if ((args[i] == "--folder" || args[i] == "--limit") && i + 1 < args.size()) {
            if (args[i] == "--folder")
                folder = QDir::cleanPath(QFileInfo(args[i + 1]).absoluteFilePath());
            else
                limit = std::max(0, args[i + 1].toInt());
            args.remove(i, 2);
        } else {
            ++i;
        }
    }
    static const QStringList kinds{"watermark", "labels", "numbered", "notitle", "noartist", "noalbum", "nonumber",
                                   "spelling", "album", "albumartist", "case", "duplicate"};
    static const QStringList subs{"summary", "list", "fix", "set", "apply", "undo"};
    const char *usage = "usage: cymtx doctor [list [kind] [--folder <dir>] [--limit N] | fix [kind] | "
                        "set <file> <field> <value> | apply <answers.json> | undo] [--json]";
    if (!subs.contains(sub) || (sub == "set" && args.size() != 3) || (sub == "apply" && args.size() != 1)
        || ((sub == "list" || sub == "fix") && args.size() > 1) || ((sub == "summary" || sub == "undo") && !args.isEmpty()))
        return fail(usage, json);
    if ((sub == "list" || sub == "fix") && !args.isEmpty() && !kinds.contains(args.first()))
        return fail(QString("%1 isn't a kind of finding. Kinds: %2").arg(args.first(), kinds.join(" ")), json);

    LibraryDoctor doctor(nullptr);
    QStringList said;
    QObject::connect(&doctor, &LibraryDoctor::message, [&said](const QString &text) { said << text; });
    auto done = [&](int count, const QString &verb) {
        // A running CymtX shows the new tags once it looks again.
        if (count > 0 && Remote::running(300))
            Remote::send({{"cmd", "rescan"}, {"args", QJsonArray()}}, nullptr, 1000);
        if (json)
            out() << QJsonDocument(QJsonObject{{"ok", true}, {verb, count}, {"said", QJsonArray::fromStringList(said)},
                                               {"undoable", doctor.undoable()}})
                         .toJson(QJsonDocument::Compact)
                  << "\n";
        else
            for (const QString &line : std::as_const(said))
                out() << line << "\n";
        return 0;
    };
    if (sub == "undo") {
        const int before = doctor.undoable();
        if (before == 0)
            return fail("Nothing to undo.", json);
        const bool whole = doctor.undoLast();
        const int count = before - doctor.undoable();
        if (!json && said.isEmpty())
            said << QString("Undid %1 fix%2.").arg(count).arg(count == 1 ? "" : "es");
        done(count, "undone");
        return whole ? 0 : 1;
    }

    // The library as the window would show it.
    const QStringList folders = Library::defaultFolders();
    QStringList paths;
    for (const Track &t : Library::scanFolders(folders, {}))
        if (t.duration <= 0 || t.duration >= Library::MinimumSeconds)
            paths << t.path;
    const QSet<QString> inLibrary(paths.cbegin(), paths.cend());

    if (sub == "set" || sub == "apply") {
        QList<LibraryDoctor::Answer> answers;
        if (sub == "set") {
            answers.append({QFileInfo(args[0]).absoluteFilePath(), args[1].toLower(), args[2]});
        } else {
            // The answers file: read once, and no further than this.
            constexpr qint64 MaxAnswers = 8 * 1024 * 1024;
            QFile file(args[0]);
            if (!file.open(QIODevice::ReadOnly))
                return fail(QString("%1: %2").arg(args[0], file.errorString()), json);
            const QByteArray bytes = file.read(MaxAnswers + 1);
            if (bytes.size() > MaxAnswers)
                return fail(QString("%1 is larger than 8 MiB; send it in parts").arg(args[0]), json);
            QJsonParseError error;
            const QJsonDocument doc = QJsonDocument::fromJson(bytes, &error);
            if (!doc.isArray())
                return fail(QString("%1 isn't a JSON list of {\"path\", \"field\", \"value\"}%2")
                                .arg(args[0], error.error == QJsonParseError::NoError ? QString() : ": " + error.errorString()),
                            json);
            for (const QJsonValue &v : doc.array()) {
                const QJsonObject o = v.toObject();
                if (!o.value("path").isString() || !o.value("field").isString() || !o.value("value").isString())
                    return fail("every answer needs \"path\", \"field\" and \"value\" as text; nothing was written", json);
                answers.append({QFileInfo(o.value("path").toString()).absoluteFilePath(),
                                o.value("field").toString().toLower(), o.value("value").toString()});
            }
        }
        // Only the library's own songs, named as the library names them.
        QList<LibraryDoctor::Answer> inside;
        for (const LibraryDoctor::Answer &a : std::as_const(answers)) {
            if (inLibrary.contains(a.path))
                inside.append(a);
            else
                said << QString("%1 isn't a song in CymtX's music folders; left alone.").arg(a.path);
        }
        const int count = doctor.applyAnswers(inside);
        done(count, "written");
        return count == answers.size() ? 0 : 1;
    }

    doctor.diagnoseFiles(paths, folders);
    if (sub == "fix")
        return done(doctor.fixCertain(args.value(0)), "fixed");

    const std::vector<Doctor::Finding> &found = doctor.found();
    if (sub == "summary") {
        QJsonObject byKind;
        int total = 0, certain = 0, open = 0;
        for (const QString &kind : kinds) {
            int count = 0, sure = 0, proposed = 0;
            for (const Doctor::Finding &f : found)
                if (Doctor::kindName(f.kind) == kind) {
                    ++count;
                    sure += f.sure;
                    proposed += !f.field.isEmpty() && !f.sure;
                }
            if (count == 0)
                continue;
            byKind.insert(kind, QJsonObject{{"count", count}, {"certain", sure}, {"toCheck", proposed},
                                            {"noProposal", count - sure - proposed}});
            total += count, certain += sure, open += count - sure - proposed;
            if (!json)
                out() << kind.leftJustified(12) << QString::number(count).rightJustified(6) << "   " << sure
                      << " certain, " << proposed << " to check, " << (count - sure - proposed) << " without a proposal\n";
        }
        if (json)
            out() << QJsonDocument(QJsonObject{{"ok", true}, {"songs", int(paths.size())}, {"findings", total},
                                               {"certain", certain}, {"kinds", byKind}, {"undoable", doctor.undoable()}})
                         .toJson(QJsonDocument::Compact)
                  << "\n";
        else
            out() << total << " findings in " << paths.size() << " songs; " << certain
                  << " certain (cymtx doctor fix writes those), " << open << " with no proposal.\n";
        return 0;
    }

    // list
    QJsonArray list;
    int shown = 0, matching = 0;
    for (const Doctor::Finding &f : found) {
        if (!args.isEmpty() && Doctor::kindName(f.kind) != args.first())
            continue;
        if (!folder.isEmpty() && QFileInfo(f.path).absolutePath() != folder && !f.path.startsWith(folder + "/"))
            continue;
        ++matching;
        if (limit >= 0 && shown >= limit)
            continue;
        ++shown;
        if (json) {
            Doctor::Tags t;
            Doctor::readTags(f.path, t);
            QJsonObject o{{"kind", Doctor::kindName(f.kind)}, {"path", f.path}, {"field", f.field},
                          {"before", f.before}, {"after", f.after}, {"certain", f.sure}, {"why", f.why},
                          {"tags", QJsonObject{{"title", t.title}, {"artist", t.artist}, {"album", t.album},
                                               {"albumartist", t.albumArtist}, {"tracknumber", t.number},
                                               {"genre", t.genre}, {"year", t.year},
                                               {"seconds", int(t.duration)}}}};
            if (!f.others.isEmpty())
                o.insert("others", QJsonArray::fromStringList(f.others));
            list.append(o);
        } else {
            out() << Doctor::kindName(f.kind).leftJustified(12) << f.path << "\n";
            if (!f.field.isEmpty())
                out() << "            " << f.field << ": " << (f.before.isEmpty() ? "(empty)" : f.before) << " -> "
                      << (f.after.isEmpty() ? "(empty)" : f.after) << (f.sure ? "" : "   (to check: " + f.why + ")") << "\n";
            for (const QString &other : f.others)
                out() << "            also " << other << "\n";
        }
    }
    if (json)
        out() << QJsonDocument(QJsonObject{{"ok", true}, {"count", matching}, {"shown", shown}, {"findings", list}})
                     .toJson(QJsonDocument::Compact)
              << "\n";
    else if (shown < matching)
        out() << shown << " of " << matching << " shown.\n";
    return 0;
}

// Installs like Hype: the skill lives in ~/.agents/skills/cymtx and is linked
// into ~/.claude/skills so every agent on the machine finds it.
bool writeSkill(QString *error, bool force, QString *where) {
    auto refuse = [error](const QString &why) {
        if (error)
            *error = why;
        return false;
    };
    const QString home = QDir::homePath();
    const QString directory = home + "/.agents/skills/cymtx";
    if (where)
        *where = directory;
    // Only replace a SKILL.md this command wrote (it starts with "name: cymtx");
    // anything else there is someone else's, so it's left alone without --force.
    {
        QFile existing(directory + "/SKILL.md");
        if (!force && existing.open(QIODevice::ReadOnly)) {
            const QByteArray head = existing.read(256);
            if (!head.startsWith("---\nname: cymtx\n"))
                return refuse(QString("%1 isn't CymtX's; left it alone (cymtx skill install --force replaces it)")
                                  .arg(existing.fileName()));
        }
    }
    if (QFileInfo(directory).isSymLink())
        return refuse(QString("%1 is a link; left it alone").arg(directory));
    QDir().mkpath(directory);
    QSaveFile file(directory + "/SKILL.md");
    const QByteArray bytes(Skill);
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit())
        return refuse(QString("%1: %2").arg(file.fileName(), file.errorString()));
    const QString link = home + "/.claude/skills/cymtx";
    QDir().mkpath(home + "/.claude/skills");
    const QFileInfo existing(link);
    if (!existing.exists() && !existing.isSymLink())
        QFile::link("../../.agents/skills/cymtx", link);
    else if (!existing.isSymLink() && error)
        *error = QString("left %1 alone; it isn't a link this command made").arg(link);
    return true;
}

int skill(const QStringList &args) {
    if (args.isEmpty()) {
        out() << Skill;
        return 0;
    }
    const bool force = args == QStringList{"install", "--force"};
    if (args != QStringList{"install"} && !force)
        return fail("usage: cymtx skill [install [--force]]", false);
    QString error, directory;
    if (!writeSkill(&error, force, &directory))
        return fail(error, false);
    if (!error.isEmpty())
        err() << "cymtx: " << error << "\n";
    out() << "Installed the CymtX skill in " << directory << "\n";
    return 0;
}

}

namespace Cli {
bool installSkill(QString *error, bool force) {
    QString note;
    const bool ok = writeSkill(&note, force, nullptr);
    if (error)
        *error = ok ? QString() : note;
    return ok;
}



// `cymtx radio search|tune` look the directory up from here (a search needs
// the network, and the control socket answers at once); playing and
// favourites go to the running CymtX.
int radioCommand(QStringList args, bool json) {
    const QString sub = args.isEmpty() ? QString() : args.takeFirst();
    if (sub == "search" || sub == "tune") {
        QString tag, country;
        QStringList words;
        for (int i = 0; i < args.size(); ++i) {
            if (args[i] == "--tag" && i + 1 < args.size())
                tag = args[++i];
            else if (args[i] == "--country" && i + 1 < args.size())
                country = args[++i];
            else
                words << args[i];
        }
        if (words.isEmpty() && tag.isEmpty() && country.isEmpty() && sub == "tune")
            return fail("tune needs words, like: cymtx radio tune jazz", json);
        Radio radio(nullptr, nullptr);
        QEventLoop loop;
        QObject::connect(&radio, &Radio::busyChanged, &loop, [&] {
            if (!radio.busy())
                loop.quit();
        });
        QTimer::singleShot(25000, &loop, &QEventLoop::quit);
        radio.search(words.join(' '), tag, country);
        if (radio.busy())
            loop.exec();
        if (!radio.error().isEmpty())
            return fail(radio.error(), json);
        const QVariantList stations = radio.stations();
        if (sub == "tune") {
            if (stations.isEmpty())
                return fail("no station matched", json);
            const QString station =
                QString::fromUtf8(QJsonDocument(QJsonObject::fromVariantMap(stations.first().toMap())).toJson(QJsonDocument::Compact));
            return remote("radio", {"play", station}, json);
        }
        if (json) {
            QJsonArray all;
            for (const QVariant &v : stations)
                all.append(QJsonObject::fromVariantMap(v.toMap()));
            out() << QJsonDocument(QJsonObject{{"ok", true}, {"stations", all}}).toJson(QJsonDocument::Compact) << "\n";
            return 0;
        }
        if (stations.isEmpty())
            out() << "No stations matched.\n";
        for (const QVariant &v : stations)
            out() << Radio::describe(v.toMap()) << "\n";
        if (!stations.isEmpty())
            out() << "\nPlay one with: cymtx radio play <uuid>\n";
        return 0;
    }
    return remote("radio", QStringList{sub} + args, json);
}


// `cymtx podcast search` asks Apple's directory from here; the rest goes to
// the running CymtX.
int podcastCommand(QStringList args, bool json) {
    const QString sub = args.value(0);
    if (sub == "search") {
        const QString words = args.mid(1).join(' ');
        if (words.trimmed().isEmpty())
            return fail("search needs words, like: cymtx podcast search history", json);
        Podcasts podcasts(nullptr, nullptr);
        QEventLoop loop;
        QObject::connect(&podcasts, &Podcasts::busyChanged, &loop, [&] {
            if (!podcasts.busy())
                loop.quit();
        });
        QTimer::singleShot(25000, &loop, &QEventLoop::quit);
        podcasts.search(words);
        if (podcasts.busy())
            loop.exec();
        if (!podcasts.error().isEmpty())
            return fail(podcasts.error(), json);
        if (json) {
            out() << QJsonDocument(QJsonObject{{"ok", true}, {"results", QJsonArray::fromVariantList(podcasts.results())}})
                         .toJson(QJsonDocument::Compact) << "\n";
            return 0;
        }
        for (const QVariant &v : podcasts.results()) {
            const QVariantMap r = v.toMap();
            out() << r.value("title").toString() << " - " << r.value("author").toString() << "  ("
                  << r.value("count").toInt() << " episodes)\n    " << r.value("feed").toString() << "\n";
        }
        if (podcasts.results().isEmpty())
            out() << "Nothing matched.\n";
        else
            out() << "\nSubscribe with: cymtx podcast subscribe <feed address>\n";
        return 0;
    }
    return remote("podcast", args, json);
}


// `cymtx server ...`. Browsing (albums, search) asks the server from here,
// with the same saved sign-in; adding reads the password from standard
// input so it never sits in the shell's history or the process list.
int serverCommand(QStringList args, bool json) {
    const QString sub = args.value(0);
    const bool fromStdin = args.removeAll("--password-stdin") + args.removeAll("--token-stdin") > 0;
    if (sub == "albums" && args.size() >= 2) {
        Servers servers(nullptr, nullptr);
        // A number is a place in `cymtx server list`; anything else is an
        // id or part of a name.
        QString id;
        const QVariantList all = servers.list();
        bool number = false;
        const int n = args[1].toInt(&number);
        if (number) {
            if (n >= 1 && n <= all.size())
                id = all[n - 1].toMap().value("id").toString();
        } else {
            for (const QVariant &v : all) {
                const QVariantMap s = v.toMap();
                if (s.value("id") == args[1] || s.value("name").toString().contains(args[1], Qt::CaseInsensitive)) {
                    id = s.value("id").toString();
                    break;
                }
            }
        }
        if (id.isEmpty())
            return fail("no such server; see: cymtx server list", json);
        QEventLoop loop;
        QObject::connect(&servers, &Servers::busyChanged, &loop, [&] {
            if (!servers.busy())
                loop.quit();
        });
        QTimer::singleShot(25000, &loop, &QEventLoop::quit);
        servers.setCurrent(id);
        if (!servers.busy())
            servers.loadAlbums();  // it was already the current one
        if (args.size() > 2) {
            loop.exec();  // the first page, then the search
            servers.search(args.mid(2).join(' '));
        }
        if (servers.busy())
            loop.exec();
        if (!servers.error().isEmpty())
            return fail(servers.error(), json);
        if (json) {
            out() << QJsonDocument(QJsonObject{{"ok", true}, {"albums", QJsonArray::fromVariantList(servers.albums())},
                                               {"songs", QJsonArray::fromVariantList(servers.songs())}})
                         .toJson(QJsonDocument::Compact) << "\n";
            return 0;
        }
        for (const QVariant &v : servers.albums()) {
            const QVariantMap a = v.toMap();
            out() << a.value("id").toString() << "  " << a.value("title").toString() << " - " << a.value("artist").toString()
                  << (a.value("year").toInt() > 0 ? QString(" (%1)").arg(a.value("year").toInt()) : QString()) << "\n";
        }
        if (servers.albums().isEmpty())
            out() << "No albums.\n";
        else
            out() << "\nPlay one with: cymtx server play " << args[1] << " <album id> [shuffle]\n";
        return 0;
    }
    if (fromStdin) {
        QTextStream in(stdin);
        const QString secret = in.readLine().trimmed();
        if (secret.isEmpty())
            return fail("nothing came in on standard input", json);
        if (sub == "add" && args.value(1).toLower() == "plex")
            return remote("server", {"add-plex-token", args.value(2), "--secret", secret}, json);
        return remote("server", args + QStringList{"--secret", secret}, json);
    }
    return remote("server", args, json);
}


// `cymtx spotify setup <client id> --key-stdin`: the Soloist key comes in on
// standard input, never on the command line.
int spotifyCommand(QStringList args, bool json) {
    if (args.removeAll("--key-stdin") > 0) {
        QTextStream in(stdin);
        const QString key = in.readLine().trimmed();
        if (key.isEmpty())
            return fail("nothing came in on standard input", json);
        return remote("spotify", args + QStringList{"--secret", key}, json);
    }
    return remote("spotify", args, json);
}

bool isCommand(const QStringList &arguments) {
    static const QStringList commands{"status", "play", "pause", "toggle", "next", "previous", "prev", "seek",
                                      "volume", "add", "playnext", "queue", "clear", "moment", "blend", "drift",
                                      "shuffle", "normalize", "repeat", "sleep", "rescan", "scan", "analyze", "lyrics", "visual", "playlist",
                                      "doctor", "skill", "grab", "ui", "radio", "podcast", "server", "follow", "spotify", "phone", "recap", "output", "mono", "speed", "help", "-h", "--help", "-v", "--version"};
    return arguments.size() > 1 && commands.contains(arguments[1]);
}

int run(const QStringList &arguments) {
    QStringList args = arguments.mid(1);
    QString command = args.takeFirst();
    const bool json = args.removeAll("--json") > 0;

    if (command == "-h" || command == "--help" || command == "help") {
        out() << Usage;
        return 0;
    }
    if (command == "-v" || command == "--version") {
        out() << "cymtx " << QCoreApplication::applicationVersion() << "\n";
        return 0;
    }
    if (command == "scan")
        return scan(json);
    if (command == "analyze")
        return analyze(args, json);
    if (command == "doctor")
        return doctor(args, json);
    if (command == "skill")
        return skill(args);
    if (command == "radio")
        return radioCommand(args, json);
    if (command == "podcast")
        return podcastCommand(args, json);
    if (command == "server")
        return serverCommand(args, json);
    if (command == "spotify")
        return spotifyCommand(args, json);
    if (command == "prev")
        command = "previous";
    static const QStringList needArgument{"seek", "volume", "add", "playnext", "blend", "drift", "shuffle",
                                          "normalize", "repeat", "sleep", "mono", "speed"};
    if (needArgument.contains(command) && args.isEmpty())
        return fail(QString("%1 needs a value; see cymtx --help").arg(command), json);
    return remote(command, args, json);
}

}
