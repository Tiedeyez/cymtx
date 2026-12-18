# What CymtX does on your computer

Audited against the source of CymtX 0.1.0. A change that adds a path, a
process or a network call updates this file in the same commit.

## What it is and what runs it

CymtX is a desktop app: one binary, `/usr/bin/cymtx`, installed by its Arch
package. It runs as you, with your user's access, like any program you
start. It is not sandboxed.

## Where it came from

CymtX was called Halo until 1.1.0. The first time CymtX starts for a user
who has Halo's folders (`~/.local/state/halo`, `~/.cache/halo`,
`~/.config/halo`, `~/.local/share/halo`), it copies each to the same place
under the name `cymtx`; it does not follow or copy symbolic links, and it
never writes into a `cymtx` folder that already exists.

It then clears away what still carries the old name, each time it starts
until none is left:

- **Halo's folders are deleted**, each one only where the `cymtx` folder
  beside it exists (so a copy that failed loses nothing), only a real
  folder named exactly `halo`, never through a link.
- **Halo's agent skill is replaced.** If `~/.agents/skills/halo/SKILL.md`
  is the file Halo's own command wrote (it opens with `name: halo`), that
  folder and the link `~/.claude/skills/halo` are removed and CymtX's skill
  is installed in their place. A skill there that Halo did not write is
  left alone.
- **`.haloignore` files are renamed** to `.cymtxignore` when a scan of your
  music folders meets one. This is the one case where CymtX renames a file
  in a music folder; it is a marker file of its own, never a song.

Three things keep the old name on purpose. The package installs
`/usr/bin/halo` as a link to `/usr/bin/cymtx`, so key bindings and scripts
that run `halo` keep working. The Omarchy plugin keeps the id
`tiedeyez.halo`, because changing it would stop updates for everyone who
has it. And CymtX does not edit your own files, so a Hyprland rule or a
script of yours that says `halo` is yours to change.

## What it needs

Qt 6 (base, declarative, multimedia, wayland), TagLib, and the `ffmpeg`
program. It talks to PipeWire through Qt to play sound.

## What it writes

| Path | What | When |
| --- | --- | --- |
| `~/.local/state/cymtx/state.json` | The queue, position, volume, settings, equalizer, moments, and whether the setup was finished or skipped | As they change, and on quit |
| `~/.config/cymtx/folders` | Your music folders, one per line: exactly the ones ticked in the setup | Only when you press Next on the setup's folders step |
| `~/.local/state/cymtx/stats.json` | Play counts and last-played times per file | After you hear half a song |
| `~/.local/state/cymtx/headphones.json` | Outputs you turned headphone correction off for, by name | When you turn it off or on |
| Your music files' tags (title, artist, album, album artist, comment, track number, genre, year) | The fix shown in the Library Doctor, or the answer you typed there for a folder | Only when you press Fix, Fix all, Fix these, Write (after Type the answer) or U (undo) there, or when `cymtx doctor fix`, `set`, `apply` or `undo` is run |
| `~/.local/state/cymtx/doctor.json` | Each Library Doctor fix: the file, the field, and the old and new value, so it can be undone. The newest 50,000 fixes are kept | When you fix or undo |
| `~/.local/state/cymtx/doctor.json.unreadable` | The Library Doctor log itself, renamed, if CymtX could not read it (damaged, or over 64 MiB). CymtX sets it aside and starts a new log; it never cuts the old one short or writes over it | At start, only in that case |
| `~/.cache/cymtx/library.json` | The list of music files with their tags and durations | After each library scan |
| `~/.cache/cymtx/analysis.json` | Tempo, loudness, true peak and silent edges per file | As songs are analysed |
| `~/.cache/cymtx/covers/*.jpg` | Album covers, cut square and scaled | When a cover is first shown |
| `~/.local/state/cymtx/sources.json` | What CymtX knows about radio stations, server songs and podcast episodes you queued (title, artist, album, length, cover address), the newest 5,000, so a restored queue still reads right. Never a password or token: a Subsonic cover address is saved unsigned | When you play or queue one |
| `~/.local/state/cymtx/radio.json` | Your favourite stations, the last 20 you played, and the addresses of stations you played (at most 2,000) | When they change |
| `~/.local/state/cymtx/podcasts.json` | Your podcasts, their episodes (newest 300 per show), where you stopped in each, and which you heard | When they change |
| `~/.local/state/cymtx/output.json` | The output you chose in the sound panel, if any | When you choose one |
| `~/.config/cymtx/servers.json` (mode 0600) | Your media servers: address, user, and the Subsonic password or API key (Subsonic signs every request with it) or the Jellyfin or Plex token (the Jellyfin password is sent once for the token and not kept; Plex's sign-in happens on plex.tv). Also Plex songs' file paths on the server | When you add or remove a server, and when Plex songs are queued |
| `~/.config/cymtx/spotify.json` (mode 0600) | Your Spotify Web API client ID (not a secret) and the sign-in's refresh token. Never the Soloist key | When you save the client ID, sign in, or forget them |
| `~/.local/state/cymtx/listens/YYYY-MM.jsonl` (mode 0600, folder 0700) | Your listening history for Recap: for each song, station or episode you listened to for 10 seconds or more, when, for how long, its file or address, title, artist, album, genre, tempo, cover id, and for radio the station's country. Never sent anywhere (the phone app gets the recap's titles and numbers, not the file list) | As you listen, unless you pause it; Forget deletes a month, a quarter, a year or all of it |
| `~/.local/state/cymtx/listens/settings.json`, `announced.json` | Whether the history is paused; which recaps were announced | When you change it; once per finished period |
| `~/Pictures/CymtX/recap-<period>.png` | A recap you saved as an image | When you press Save as image |
| `~/.config/cymtx/phone.json` (mode 0600) | Whether the phone remote is on and shared, its port, and its secret token | When you change it |
| `~/.local/share/cymtx/soloist/` | Spotify's Soloist player (downloaded from Spotify when you ask) and the data and cache folders Soloist keeps: its copy of your key, its session, and a cache of at most 512 MiB. Forget my Spotify keys deletes the data folder | When you download Soloist, give it your key, and while it runs |
| `~/.cache/cymtx/lyrics/*.json` | Lyrics found on lrclib.net, or a note that none were, one file per song | Only with online lyrics on, after a lookup |
| `~/.local/state/cymtx/lyrics.json` | Whether online lyrics is on, whether lyrics are shown, and per-song timing nudges | When you change them |
| `$XDG_RUNTIME_DIR/cymtx.sock` | The local socket the `cymtx` command talks to | While CymtX runs |
| `~/.agents/skills/cymtx/SKILL.md` and the link `~/.claude/skills/cymtx` | A skill for coding agents | When you run `cymtx skill install`, press an "Ask my agent" button, or start CymtX where Halo's skill was installed. An existing `SKILL.md` that CymtX didn't write, or a folder that is a link, is left alone unless you add `--force`; an existing `~/.claude/skills/cymtx` that isn't a link is never touched |
| A `.png` path you name | A picture of the window | Only on the socket command `grab`, and never over an existing file |

Every file is written beside its target and renamed into place, so a crash
never leaves half a file.

**Everything CymtX writes is private to you.** CymtX sets its file-creation
mask to `077` first thing at start, so its folders are `0700` and its files
`0600`, and other accounts on the computer can't read your queue, play
history, lyrics or Library Doctor log. CymtX's three folders
(`~/.local/state/cymtx`, `~/.cache/cymtx`, `~/.config/cymtx`) are checked at each
start, and anything an older build left readable is set back to `0700` /
`0600`. Only your own regular files and folders are changed; symbolic links
are never followed.

**CymtX never moves, renames or deletes a music file.** It changes one only
through the Library Doctor, and only its tags: a fix you press in the
window, or a `cymtx doctor fix`, `set` or `apply` command that you or a
coding agent working for you runs. Those commands write only to songs in
your music folders, refuse any other path, and log every write to the same
undo log. CymtX never edits your Omarchy or Hyprland configuration.

**"Ask my agent" starts another program.** On the Library Doctor page, a
button for each coding agent found on your computer (`claude`, `opencode`,
`codex`) installs the CymtX skill if it is missing and runs
`xdg-terminal-exec` with that agent and one fixed sentence asking it to fix
what is left. Nothing from your songs is put on that command line, no shell
reads it, and CymtX sends nothing anywhere itself. What the agent then
does, including any network use, is that program's own and is covered by
its terms, not this page. "Copy the request" puts the same sentence on the
clipboard and starts nothing.

## What it reads

- Every audio file under your music folders: the folders listed in
  `~/.config/cymtx/folders` (or `$CYMTX_MUSIC`), or without that file your
  desktop's music folder (`XDG_MUSIC_DIR` in `~/.config/user-dirs.dirs`)
  and `~/Music`: their tags, durations and
  embedded covers through TagLib, and their audio through ffmpeg. Image
  files in those folders, for covers. Files named `.cymtxignore` or
  `.nomedia`, to skip a folder.
- The answers file you name in `cymtx doctor apply <file>`: read once, up to
  8 MiB, as a JSON list of tag values. Nothing in it is run.
- For the song playing: a `.lrc` file beside it with the same name, and
  lyrics in its tags, for the lyrics view.
- `~/.local/state/omarchy/current/theme/colors.toml` for the accent colour
  (or `colors.toml` in the folder `$CYMTX_THEME_DIR` names, when it is set:
  a way to check a theme without switching to it),
  `$OMARCHY_LANGUAGE_FILE` or `~/.config/omarchy/language` (under
  `$XDG_CONFIG_HOME` when set) for the language, and
  `$OMARCHY_PATH/default/i18n/locales.json` for number formats.
- While the phone remote's Settings lists themes: the folder names in
  `~/.config/omarchy/themes` and `$OMARCHY_PATH/themes` (at most 300), each
  one's `colors.toml` for its colours, and for an Omarchy theme that names
  the machines it is made for (a `hardware` file), that file and
  `/sys/firmware/devicetree/base/compatible`, so it lists the same themes
  `omarchy-theme-list` does.

- While the setup is open (the first run, and Ctrl+, after that): the names
  of the files in the folders it offers, to count the songs in each. Those
  are your music folders, `~/Downloads`, a `Music` folder on a drive mounted
  under `/run/media/<you>` or `/media/<you>` (at most 16 drives looked at),
  and any folder you add there. Only names are read, never contents; the
  count stops after 300,000 files; and a folder you don't tick is not read
  again.

It reads nothing else in your home folder. The setup's "Add a folder" window
is a folder picker that lists folders as you browse them; CymtX keeps only
the folder you pick.

## Processes it starts

| Process | When |
| --- | --- |
| `ffmpeg` | One per song being played or prepared (at most two at a time, plus a seek), decoding to a pipe |
| `ffmpeg` (phone) | While playing on the phone: encodes CymtX's mix from a pipe to MP3 on a pipe; no files, no network |
| `nice -n 19 ffmpeg` | Once per song in your library, one at a time, to analyse it; at the lowest CPU priority |
| `hyprctl -j getoption decoration:rounding` | Once a second while CymtX is open, to match Hyprland's window corners |
| `hyprctl dispatch` (focus CymtX) | When a second `cymtx open` or an MPRIS Raise asks to bring the window forward |
| `pw-dump`, `pactl get-default-sink` | While you follow another app or play Spotify, to find that app's own sound stream (or the default output) |
| `pw-record` | While you follow another app or play Spotify: captures that one stream, or what one output plays if you choose "Draw everything that plays", only to draw the visuals. It is always given an explicit target and told never to fall back to another one, so a target that goes away ends it rather than opening the microphone. Nothing is recorded to disk, played again or sent |
| `tar` | Once, to unpack Soloist after you ask CymtX to download it |
| `soloist` (Spotify's player) | While you use Spotify in CymtX: `--pair` once, then the player itself with its control socket on 127.0.0.1 |
| `tailscale status --json` | When the phone remote starts, to learn your tailnet login and address |
| `tailscale serve --bg --set-path /cymtx ...` | Only when you press Share to my tailnet (`... off` when you stop sharing) |
| `omarchy-theme-set <theme>` | Only when you pick a theme in the phone remote's Settings: from `$OMARCHY_PATH/bin` (or `/usr/share/omarchy/bin`, then `/usr/bin`), one argument, which must be one of the theme folders the phone was offered; at most once every three seconds. It changes the whole desktop's theme, as picking it in Omarchy's menu would, and keeps running if CymtX closes |

Each tool is run from `/usr/bin` (then `/bin`, `/usr/local/bin`), and from
your `PATH` only when it isn't installed there, so an executable placed in a
personal folder such as `~/.local/bin` can't stand in for `ffmpeg`. ffmpeg
gets `-protocol_whitelist file` on every local file, so a file that is really
a playlist (HLS, concat) can't make it open a network connection. For radio,
server songs and episodes ffmpeg reads only from CymtX's own relay on
127.0.0.1 (`-protocol_whitelist http,tcp,crypto` and an audio-only
`-format_whitelist`); it never reaches the internet itself.

API keys never leave your computer except to the service they belong to,
and never sit where other programs can read them. The Soloist key is never
put on a command line (where any program running as you could read it from
the process list): CymtX hands it to Soloist once on Soloist's standard
input (`soloist setup-api-key`, Soloist 1.4.0 and later), Soloist keeps it in
its data folder, and CymtX forgets it. A Soloist too old to take it that way
is refused, with no fallback. Error messages are cut to the server's name,
so an address carrying a token is never shown.

The uncomfortable part: the first time CymtX sees a large library, it decodes
every song once to analyse it. On a big library that is hours of background
work at the lowest priority; it uses CPU (and battery) while it runs, and it
is what Blend and Drift learn from. Results are cached, so it happens once
per file.

## Network

Only for what you use. Your own music and lyrics lookups (off by default)
work as before; the radio, podcasts, a server and Spotify reach the network
when you open them. There is no telemetry, no analytics, no CymtX account
and no automatic updates. Every request has a timeout, a size cap and at
most five redirects (never from https to http), and is sent with the
User-Agent `CymtX/<version> (+https://github.com/Tiedeyez/cymtx)`.
Everything a server sends is shown as plain text.

**Addresses from a listing or a feed** (radio stations and their logos,
podcast feeds, episodes and art, another app's cover art) never reach this
computer or your home network. CymtX looks the name up itself, refuses it
unless every address it resolves to is on the public internet (not
loopback, private, link-local, CGNAT/Tailscale, multicast or reserved, also
when written as an IPv4-mapped, NAT64 or 6to4 address), and connects to the
address it checked, with the name kept for the Host header and the TLS
certificate check. Each redirect is looked up and checked the same way
before it is followed. Addresses you type yourself (your own server) are
not limited this way.

**The relay.** Network audio never goes from the internet to ffmpeg
directly: CymtX fetches it and hands it to ffmpeg through a relay on
127.0.0.1 (a random port and a random 128-bit path). Server tokens stay in
CymtX; seeking works through it; a station's song titles (ICY metadata) are
read out on the way; .pls and .m3u playlists are followed and HLS playlists
rewritten so every segment and key comes through the relay too.

**Radio** (the Radio page, `cymtx radio`): `GET` requests to
`all.api.radio-browser.info` (the directory's server list) and to one of
its servers for searches, tags and countries; when a station starts, one
`GET .../json/url/<station>` (how the directory counts listens); then the
station's own stream and logo, wherever the directory says they are.

**Around the world** (the Travel button on the Radio page, `cymtx radio
travel`): once, `GET .../json/countries` for the list of countries; then
at every stop `GET .../json/stations/bycountrycodeexact/<country>` for that
country's 40 most-voted working stations, one of which plays. Which
countries you visited stays in memory only.

**Podcasts** (the Podcasts page, `cymtx podcast`): searches go to
`itunes.apple.com/search` (Apple's public podcast directory, no account).
Each show you subscribe to is read from its own feed when you add it, then
at most every four hours while CymtX runs, and when you press refresh.
Episodes' audio and art come from wherever the feed says; podcast hosts
often send them through tracking redirects first.

**Your server** (the Servers page, `cymtx server`): only the address you
enter. Subsonic requests carry your user, a fresh random salt and
md5(password + salt) in the query (the protocol's design); Jellyfin and Plex
requests carry their token in a header. A server reached over http sends
these unencrypted; the page says so. Plex sign-in: `POST
https://plex.tv/api/v2/pins`, your browser opens plex.tv, and CymtX asks
plex.tv for the token every two seconds for up to five minutes.

**Spotify** (the Spotify page, `cymtx spotify`): the download of Soloist
from `https://soloist-builds.spotifycdn.com/` when you press Download
(unpacked only if it came over https from that host after every redirect;
Spotify replaces the archive in place and publishes no checksums, so CymtX
records the SHA-256 of what it installed in
`~/.local/share/cymtx/soloist/bin/soloist.tar.gz.sha256`);
sign-in through `accounts.spotify.com` in your browser, which sends you back
to `http://127.0.0.1:47853/callback`, where CymtX listens only during
sign-in; the Web API at `api.spotify.com` for your playlists, saved albums,
liked songs and search. Soloist itself talks to Spotify as Spotify's player.
Spotify's rules forbid mixing or changing its music, so Soloist plays to
your speakers directly and Blend, Drift, the equalizer, loudness and
headphone correction never touch it; its sound is captured only to draw.

**Follow** (the Follow page, `cymtx follow`): no network. It reads another
app's song over MPRIS on your session bus and its sound through PipeWire.

**Phone remote** (off by default; the Phone page, `cymtx phone`): a web
page on 127.0.0.1. On your tailnet only after you press Share, through
`tailscale serve` (never Funnel). Every request needs the secret token in
the address; on the tailnet, Tailscale's login header must be yours. It is
a web app (it can go on the Home Screen) with your albums, artists, songs,
playlists, radio, podcasts, the queue and the sound settings. Titles,
artists, albums, durations and covers go to the phone; file paths never
do: a song is named by 16 characters of a hash of its path, and the phone
can only play songs, stations and feeds CymtX itself listed for it. The
app's files are built into CymtX, and its content security policy lets it
load nothing from anywhere else.

**Playing on the phone** (the page's "Play on this phone", the Phone
choice in the sound panel, or `cymtx output phone`): CymtX's own mix, what
the speakers would have played, is encoded to MP3 (256 kbit/s, about 2 MB
a minute) and streamed to that page through the same address, token and
login check; the speakers go quiet. Only sound goes out: no titles, tags or
paths in the stream. It is never remembered, so CymtX always starts on the
computer, and turning the phone remote off brings the sound back. Spotify
and the apps CymtX follows keep playing on the computer.

**The phone's visuals**: while Now Playing on the phone shows a visual (or
its small playing meter shows) and the music plays, the page asks for
`api/visual`, through the same address, token and login check. Up to 30
times a second it gets numbers only: the 64 spectrum bands, the beat and
the loudness, for the Phosphor visual a 128-point scope trace, and when
the phone is the speaker, how many seconds into its own audio stream the
frame belongs (the page names its stream with a random word for that).
No titles, tags or paths. The page closes it when it is hidden, paused,
or set to hold still.

**Themes from the phone**: the page takes its colours from your current
Omarchy theme (its name, light or dark, background, text and accent, in
`api/status`). Settings asks `api/themes` for the installed themes (their
names and those three colours), through the same address, token and login
check. Picking one sends its folder name to `api/theme`; CymtX runs
`omarchy-theme-set` with it only if it is one of the themes it listed, and
refuses a second switch within three seconds.

**Online lyrics** (the "Turn on online lyrics" button, or
`cymtx lyrics online on`): when a song starts and no lyrics for it are on
this computer or already cached, CymtX asks lrclib.net, a free lyrics
database, over HTTPS:

- `GET https://lrclib.net/api/get` with the song's title, its first artist,
  album, and length in whole seconds; if that misses,
- `GET https://lrclib.net/api/search` with the title and first artist.

The request carries the User-Agent `CymtX/0.1.0 (Omarchy music player)` and
nothing else about you: no file paths, no account, no identifier. LRCLIB
sees your IP address, as any website would, and which songs you play.
Redirects are followed only within the same site, at most three, and a reply
over 2 MiB is cut off and treated as a failed lookup. The lyrics address is
https only (plain http is accepted just for a server on this computer, which
the tests use). Each
song is looked up once: the answer, or the fact that there was none, is
cached (a miss is asked again after a week). When LRCLIB asks clients to
slow down, CymtX waits as long as it says. `cymtx lyrics online off` stops
all of it; the cache stays until you delete `~/.cache/cymtx/lyrics`.

Locally, CymtX listens only on a socket that only your user can open, in
your private runtime folder (`$XDG_RUNTIME_DIR`). Without one, CymtX opens no
socket at all rather than fall back to the shared `/tmp`, and terminal
commands say CymtX isn't reachable. One command is at most 64 KiB; a
connection that sends more without a newline is closed. CymtX also
registers `org.mpris.MediaPlayer2.cymtx` on your D-Bus session bus so media
keys and bar widgets can control it.

Anything running as your user can send commands on that socket or over
MPRIS: play, pause, queue files, change settings (online lyrics included),
or save a picture of the window to a new `.png` file.

## The bar widget (CymtX Player plugin)

The repository is also an Omarchy plugin, `tiedeyez.halo`, a bar widget
with a small player in a popup. It runs only `/usr/bin/cymtx`, never through
a shell, with one of a fixed list of commands: `status`, `toggle`, `next`,
`previous`, `moment`, `lyrics`, `seek`, `volume`, `shuffle`, `blend`,
`drift`, `repeat`, `sleep`, `visual` (each with `--json`) and `open`. The
only values it passes are whole numbers in a range (a second to seek to, a
volume, sleep minutes) and a few fixed words (`on`, `off`, `all`, `one`,
`next`, `previous`); text from a song, a setting or a reply is never part
of a command. So from the bar you can do what those commands do: play,
pause, skip, seek, change CymtX's volume and modes, start or stop the sleep
timer, save a moment and switch the visual. It cannot add or remove songs,
touch playlists, write tags or change any other setting.

It polls `status` every 3 to 15 seconds (every 2 while the player is open),
asks for the lyrics once a second only while the player is open and the
song has lyrics with times, reads at most 64 KiB of a reply, and stops a
command after five seconds. Asking for the lyrics reads what CymtX already
has; it does not turn online lyrics on or start a lookup of its own. It
shows the cover CymtX already cached in `~/.cache/cymtx`, and only opens it
if it is a local `.jpg` or `.png`. It writes no files, changes no
settings, and opens no network connection. What it shows (title, artist,
album, lyric lines) is drawn as plain text. While a song plays, its bar
icon is three small bars that move on a timer; they are decoration, drawn
from a fixed pattern, and the widget reads no audio.

## How to check this yourself

```sh
grep -rnE "QNetwork|QTcp|QUdp|connectToHost" src/        # network code: src/lyrics.cpp only
grep -rnE "QProcess|posix_spawn|startDetached" src/       # every process it starts
grep -rnE "QSaveFile|mkpath|QFile::link|\.save\(" src/    # every place it writes
```

While CymtX runs, `ls -l /proc/$(pgrep -x cymtx)/fd` shows what it has open,
and `ss -xp | grep cymtx` shows its one local socket.

## Maintainer and licence

Tiedeyez. MIT licence.
