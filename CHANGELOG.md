# Changelog

CymtX follows [semantic versioning](https://semver.org). Each release has
notes on its GitHub release page as well.

## 1.4.0 (2026-12-17)

- **Four new visuals**, drawn the same on the computer and the phone, each a
  small simulation the music runs. **Ember**: a fire whose bed flares where
  the music is loud, bass in the middle; louder music burns taller.
  **Pond**: water lit from the side; each beat drops a stone where the
  loudest part of the music sits, and the highs keep a light rain going.
  **Lava**: seven soft blobs, one for each part of the spectrum, swelling
  with it and merging where they meet. **Colony**: the Game of Life, seeded
  on the beat where the music is loudest, young cells bright and dying ones
  trailing off. They run at a fixed pace, so they move the same at 30
  frames a second on a phone and at 144 on a fast monitor. V, the phone's
  tap on the cover and `cymtx visual ember|pond|lava|colony` reach them.
- **The phone wears your theme.** The phone remote takes its background,
  surfaces, text and accent from the computer's Omarchy theme (text kept at
  7:1 contrast on every theme), and Settings there lists your installed
  themes: pick one and the computer switches to it. CymtX runs
  `omarchy-theme-set` only with a theme it listed itself, as one argument,
  at most once every three seconds (DISCLOSURE.md, "Processes it starts").
- docs/REVIEW.md now describes the 1.3.3 address check.

## 1.3.3 (2026-12-17)

A security release, found by the Omarchy marketplace's review of 1.3.2.

- **A station's name is checked for where it really leads.** 1.3.2 refused
  radio and podcast addresses written as a private address, but a name was
  let through and looked up later, so a name pointing at your router or this
  computer still got there. Now every name from a station listing or a
  podcast feed is looked up first, every address it gives must be on the
  public internet, and CymtX connects to the address it checked, so a second,
  different answer from the name's DNS can't send it anywhere else. Every
  redirect gets the same check before it is followed.
- Multicast, reserved and benchmark ranges are refused too, and so are
  private addresses written as NAT64 or 6to4 IPv6 addresses.

## 1.3.2 (2026-12-10)

Another security release found with [Tend](https://github.com/Tiedeyez/tend):
each fix was built on its own branch and merged after review and the full
test suite.

- **Radio and podcasts stay off your home network.** An address that comes
  from a public station listing or a podcast feed, and every redirect it
  takes, can no longer point CymtX at this computer, your router or other
  private addresses.
- **Your Plex or Jellyfin sign-in stays with your server, even on a
  redirect.** A request that carries your sign-in now follows a redirect
  only to the same server.
- **Spotify's Soloist comes only from Spotify.** CymtX unpacks the Soloist
  download only if it came over https from Spotify's own download host,
  after every redirect, and records the SHA-256 of what it installed.
  Spotify replaces the download in place and publishes no checksums, so
  CymtX checks where it came from, not a fixed hash.
- The phone remote reports a missing page file instead of sending an empty
  page, and two build warnings are gone.

## 1.3.1 (2026-12-09)

A security and reliability release. Every fix here was found by an agent
looking at the code with [Tend](https://github.com/Tiedeyez/tend), built on
its own branch, and merged only after review and the full test suite.

- **The phone remote keeps strangers' devices out.** When the remote is shared
  on your tailnet, a request now has to carry your Tailscale login. Before,
  a request with no login at all (as tailscale sends for tagged devices,
  such as servers) got in with the link alone.
- **Cover art stays inside its folder.** The phone remote's cover address
  only accepts real album ids, so a crafted address can't read files outside
  the cover cache.
- **Your Plex or Jellyfin sign-in stays with your server.** When a server's
  stream is a playlist that names another host, CymtX no longer sends your
  server's token to that host.

- **Sound on the phone after headphones change.** When iOS stops the sound
  by itself (Bluetooth headphones connected or taken off, a call, a reloaded
  page), the phone's play button now shows play, one tap brings the sound
  back, and the computer pauses with it. A stream that gets stuck starts
  again after eight seconds.

## 1.3.0 (2026-12-08)

- **Six ways to see your albums.** Beside the grid: a graph of artists and
  who features whom, a word cloud of artists, a timeline of covers stacked
  by year, a treemap of where the hours go, and a galaxy with the most
  played at its core. Tabs or G switch between them; the choice is kept.
  Cloud counts album artists, everyone credited on a song, or plays, and a
  click shows that name's albums with Play and Add to queue; Galaxy rings
  albums by when you last played them, with Rediscover for the rim. Songs
  gets List, Graph, Cloud and Galaxy drawn from the songs themselves.
  A seventh view, Sphere, puts every cover on a globe you can spin any way
  (Songs: the names credited on them). Every map holds 60 fps on 2,400
  songs; the song galaxy went from 5 to 60.
  Each has its own physics: a force-directed graph with albums on springs,
  words that fall together and can be thrown, covers that drop and bounce
  into their year, tiles on springs, and covers in real orbits. Pick
  things up and throw them; maps pan with momentum. They sleep once still.
- **Internet radio.** About 50,000 live stations from radio-browser.info,
  searchable by name, genre and country, with favourites. A station's song
  shows as the title when it sends one; a station that drops is dialled
  again. HLS stations and .pls/.m3u links play too.
- **Recap.** Your listening for a month, a quarter, a year or all time:
  minutes, plays, days and your longest streak, the change from last time,
  top songs, artists, albums and genres, the first song, your biggest day,
  the song on repeat, the hours you listen, artists new to you, radio
  countries, podcasts, tempo, and a listening persona with its reason. Make
  a playlist of the top songs or save it as an image. On the phone app too,
  and `cymtx recap`. Worked out on this computer from a listening history
  that never leaves it; pause it or forget any period. A note in CymtX when
  a month, quarter or year is ready.
- **Around the world.** Travel on the Radio page (and the phone, and
  `cymtx radio travel`) plays a well-loved station from a different country
  at every stop: 5, 10, 20 or 30 minutes a stop, or until you skip. Next
  takes you to the next country.
- **Podcasts.** Search Apple's directory or paste a feed; new episodes
  arrive by themselves; every episode carries on where you left it.
- **Your server.** Navidrome and other OpenSubsonic servers, Jellyfin and
  Plex: browse, search and play the original files, with Blend, the
  equalizer and the visuals. Credentials stay in a file only you can read.
- **Follow another app.** CymtX shows, draws and steers whatever Spotify,
  a browser (YouTube Music, Apple Music, Tidal, SoundCloud) or any MPRIS
  player is playing. It listens only to draw; the other app keeps playing.
- **Spotify** through Soloist, Spotify's own player for Linux (Premium):
  playlists, saved albums, liked songs and search. Spotify's rules forbid
  mixing or altering its music, so Blend, Drift, the equalizer and loudness
  levelling leave it alone. Your Soloist key goes to Soloist once, privately
  (never on a command line), and CymtX doesn't keep it; Soloist 1.4.0 or
  later is required for that.
- **CymtX on your phone.** A full phone app, on your tailnet only when you
  share it, behind a secret link and your Tailscale login: albums, artists
  and song search, playlists, radio, podcasts, the queue (reorder, remove),
  Now Playing and the sound settings, in your Omarchy theme's accent. Add
  it to the Home Screen from Safari's Share menu.
- **Play on your phone.** The phone remote can be the speaker: "Play on
  this phone" streams CymtX's own mix (crossfades, EQ and all) to the page,
  and the computer goes quiet; "Play on the computer" brings it back. Lock
  screen controls work. Also in the sound panel and `cymtx output phone`.
- **The visuals on your phone.** Now Playing on the phone draws the pixel
  visuals (Ring around the cover, Skyline, Phosphor, Pulsar, Waterfall,
  Warp and Aurora) as the same LED wall as the desktop; tap the cover to
  change. CymtX measures the music on the computer and sends the phone 64
  numbers a frame, so the phone does no audio work and the visual keeps
  time with what you hear, even when the phone is the speaker and two
  seconds behind. Titles decrypt into place, the playing song has its
  little pixel meter, loading shows the pixel loader, and Settings has the
  pixel wordmark. Reduce Motion, or Calm in CymtX, holds it all still.
- **Sound panel.** Choose the output, mono, and playback speed (0.5x to 2x,
  pitch kept).
- **Flowtunes** tunes show as Flowtunes, in their genre.
- Network audio reaches ffmpeg only through a relay on 127.0.0.1, so server
  tokens never appear on a command line and seeking still works; local
  files still allow no network at all.
- The first run offers radio, podcasts, a server or Spotify when there is
  no music on the computer. New places sit under Listen in the sidebar.
- Agents: `cymtx radio`, `podcast`, `server`, `follow`, `spotify`, `phone`,
  `output`, `mono`, `speed`. See DISCLOSURE.md for every connection, file
  and process these add.

- **One ignore file covers a whole folder tree.** A `.cymtxignore` or
  `.nomedia` file now hides every folder inside its folder too, not only its
  own files, so a music project's stems, bounces and takes stay out of the
  library with one marker at the top.

## 1.2.0 (2026-12-05)

- **Ask my agent.** The Library Doctor page has a button for each coding
  agent on your computer (Claude Code, OpenCode, Codex). It installs the
  CymtX skill if it is missing and opens the agent in a terminal with one
  fixed request to fix what the Doctor couldn't be sure of. With no agent
  installed, the button copies the request instead.
- **Genre and year.** `cymtx doctor set` and `apply` write `genre` and
  `year` as well, logged and undone like every other tag, and
  `cymtx doctor list --json` shows them.
- **Nothing is left called Halo.** After taking over Halo's folders, CymtX
  now removes them; it replaces the agent skill Halo installed with its
  own; and a `.haloignore` file is renamed `.cymtxignore` when a scan meets
  it. The `halo` command and the plugin id `tiedeyez.halo` stay, so key
  bindings and plugin updates keep working.
- **Spanish and Danish everywhere.** 134 lines added since 1.0 (the first
  run, the Library Doctor's newer pages, Siege, the deck controls) showed
  in English; every one is translated now. English counts read properly
  too ("1 tag", not "1 tag(s)"). The tests now fail if a line is ever left
  untranslated.
- **The decks say CYMTX.** The Turntable and Hologram decks were still
  lettered HALO; both are rendered again with the new name.
- **Cymatics starts quietly.** The Cymatics visual no longer logs a
  "binding loop" warning when it starts.

## 1.1.0 (2026-11-27)

Halo is now CymtX: the same player, named for cymatics, the shapes sound
makes, and built round them.

- **A new name.** The app, its command, its package and its files are
  `cymtx`. The first start takes a copy of everything Halo kept (settings
  and queue, playlists, music folders, the analysis and cover caches), so
  nothing is set up or analysed again; Halo's own folders are left as they
  were. The package takes Halo's place and keeps a `halo` command for
  scripts and bar widgets that still call it. Playlists and `.haloignore`
  files from Halo still work. `HALO_*` environment variables are now
  `CYMTX_*`.
- **Cymatics, a new visual and the one CymtX opens with**
  (`cymtx visual cymatics`): sand on a round plate shaken by the song,
  worked out from the plate's physics. The plate's modes (the free-edge
  solutions of the plate equation, tested against Leissa's table) ring to
  the spectrum, each in its own time; thousands of grains walk to where the
  plate is still, take up room, and are thrown by every beat; and the
  whole is mirrored into a mandala whose fold comes from the song.
- **The Halo visual is gone.** Cymatics takes its place, and there are
  twelve visuals as before. If Halo was the visual you had chosen, CymtX
  opens on Cymatics; any other choice is kept. `cymtx visual halo` is no
  longer a name, and the numbers after `aurora` moved down by one
  (`turntable` 9, `hologram` 10, `cymatics` 11), so scripts should use the
  names.
- **The window's background is the same plate**, in place of the water:
  sand only, dim and in the accent. A click knocks the plate. Text over it
  still reads at 7:1.
- **A new icon and wordmark**: a Chladni figure in square pixels, and CYMTX
  in the pixel letters.
- **Loud masters no longer fill the pixel visuals solid.** Ring, Skyline,
  Pulsar, Waterfall and Aurora now measure each band against the music's
  own average, so a compressed master shows its peaks instead of one block.
- **Ring**: each ray runs from the accent at the cover to the theme's cyan
  at its end, with a hot tip on the ones that reach far.
- **Bars**: the cover stands on top of the bars instead of behind them.
- **Skyline**: coloured by height, deep blue at the street and the accent
  only on its towers, each with one hot cell at its tip.
- **Pulsar**: steep slopes are joined lines, not scattered dots, and the
  peaks carry the light instead of the flat run beside them.
- **Skyline, Pulsar and Warp** put their middle on the song's side of a
  wide window instead of under the text.
- **Phosphor** shows a shorter slice of sound, so a note's shape reads.

The bar widget grows into a small player.

- **A player in the bar.** Click the CymtX widget for the cover, a seek bar
  you can drag, shuffle and repeat, Blend and Drift, the sleep timer, a
  moment button, CymtX's own volume, the line being sung, the song's tempo
  and loudness, its place in the queue, and a button that switches the
  visual. The clock runs smoothly between replies, and a change shows at
  once instead of after the next poll.
- **In the bar itself**, the album cover sits before the song when there
  is one (`"artwork": false` hides it), a thin line shows how far the song
  is (`"progress": false` hides it), and the wheel can change the volume
  instead of skipping (`"scroll": "volume"`).
- **Click now opens the player and right click opens CymtX**, the reverse
  of before; `"click": "open"` in the widget's settings puts it back.
- **`cymtx status --json` names the cover** (`cover`, the cached picture's
  path) once the album's art is cached, for the widget and for scripts.
- The widget still runs only `/usr/bin/cymtx` with a fixed list of commands.
  The values it passes are whole numbers in a range and a few fixed words;
  the list and the checks are in `plugin/CymtXStatus.js` and are tested.

Library Doctor, made to hold up on a badly kept library.

- **`cymtx doctor`, for the terminal and for your agent.** `cymtx doctor`
  sums up what is wrong, `list` shows the findings with each file's tags
  (`--json` for an agent), `fix` writes the certain fixes, `set` and `apply`
  write answers from outside (one tag, or a JSON list undone together), and
  `undo` takes the last of them back. No window is needed, nothing touches
  the network, only songs in your music folders can be written, and every
  write goes through the same checks and undo log as the window. The skill
  (`cymtx skill install`) now teaches a coding agent to finish a library the
  Doctor couldn't: answer what it recognises, leave the rest, say what it
  changed.

- **A pile of loose songs is not an album.** The music folder itself, a
  folder such as Downloads, and a large folder whose songs are neither
  numbered in turn nor agreed on an album are no longer offered the
  folder's name as their album, "Various Artists" as their album artist, or
  an artist from their neighbours. Before, 500 loose songs in Downloads
  would all have been offered the album "Downloads".
- **Fix all writes only what is certain.** A fix read from the file's own
  tags, or matching a name your library already uses, is certain. A fix
  judged from a folder's name or from the neighbouring songs says so ("To
  check: from the folder's name") and is applied one song at a time, or a
  folder at a time with **Fix these**.
- **Type the answer.** Where nothing on the computer says who a folder's
  songs are by, or what album they are, you can type it once and it is
  written to all of them.
- **U undoes the last thing you did, whole:** one fix, or everything one
  Fix all, Fix these or typed answer wrote.
- **New checks:** a track number missing though the file's name starts with
  one; the same artist spelled two ways ("Lil' Wayne" beside "Lil Wayne");
  an album name most of the folder doesn't share; video and upload labels
  in titles ("(Official Video)", and a video's id on a file's name); titles
  that are only "Track 07"; tags that say nothing ("Unknown Artist");
  names in all capitals or all small letters.
- **More artists found:** from "Artist - Song" in a title, and from a known
  artist a title opens or closes with ("BANG BANG-YOUNG JEEZY"). "Various
  Artists" is no longer copied into a song's artist.
- A missing album is taken from the album the folder's other songs name
  before the folder's own name. The list keeps its place after a fix.
- **Library Doctor: a missing artist from the folder's name.** A folder
  whose name opens with an artist your library already knows (a lead artist
  on three songs or more) gives that artist to its songs that have none:
  `lil-wayne-homecoming-2011` proposes "Lil Wayne". A one-word name counts
  only when a dash sets it apart (`Drake - So Far Gone`). A song whose own
  file name credits someone else (`14. Pandemonium Rick Ross.mp3`,
  `14 Erykah Badu-Jump Up.mp3`) is still only pointed out; guests in
  brackets don't count.

## 1.0.3 (2026-11-24)

- **A first-run setup.** The first time Halo opens it asks where your music
  is: your music folder, Downloads and a Music folder on any plugged-in
  drive are listed with a live count of the songs in each; tick the ones to
  play, or add your own. A second step turns Blend, Drift, even loudness and
  online lyrics on or off, each with a line on what it does; a third reads
  the library and shows the keys worth knowing. All of it works from the
  keyboard (arrows, Space, Enter; Esc skips). Before, Halo asked only when it
  found no music at all. **Ctrl+,** opens the setup again at any time, which
  is now also how you take a folder out of the library.

Library Doctor, after a run over a real mixtape collection.

- **Album names from folders named like web addresses.** A folder such as
  `lil-wayne-tear-drop-tune-part-3-2010` was read as "lil - wayne - tear -
  drop - tune - part - 3 (2010)". It is now "Lil Wayne Tear Drop Tune Part 3
  (2010)", an archive's date stamp on the end (`_202511`) is dropped, and a
  name written all in small letters gets its capitals. The Albums page uses
  the same names for albums without a tag.
- **More missing artists can be filled in.** From a scene release's file
  names (`02-dj_drama_and_lil_wayne-getem.mp3` gives "DJ Drama And Lil
  Wayne"), or from the folder when at least two thirds of its other songs
  share one lead artist. Names the Doctor can't be sure of are still only
  pointed out.
- **Album artists: guests, pairs and split tapes.** "Lil Wayne Feat. Bun B"
  now counts as Lil Wayne. The Doctor used to give the whole folder to
  whichever name appeared most, even at 15 songs against 13. Now one artist
  needs two thirds of the folder; a joint credit ("Juelz Santana & Lil
  Wayne") wins when the songs are by the pair or by one of them; anything
  else is proposed as "Various Artists".
- **A title that is only a site's stamp.** "DJ Drop Mixtapetrap.com" was
  proposed as "Young Jeezy - DJ Drop Mixtapetrap.com", stamp and all. It is
  now "DJ Drop"; when nothing usable is left, the song is pointed out with no
  fix offered.
- **The undo log can't be lost to its own size.** Halo read at most 8 MiB of
  the log; a longer one would have failed to load and been replaced by an
  empty log at the next fix. It now reads up to 64 MiB, keeps the newest
  50,000 fixes, and a log it can't read is set aside as
  `doctor.json.unreadable`, not written over.

## 1.0.2 (2026-11-23)

- **The bar icon dances.** While a song plays, the note in the bar becomes
  three small pixel bars that keep moving, and it is the still note again
  when you pause. `"equalizer": false` in the widget's settings keeps the
  note; Omarchy's reduce-motion setting does too. The bars are decoration:
  the widget still runs only the five `halo` commands and reads no audio.

## 1.0.1 (2026-11-23)

Fixes from the Marketplace review of 1.0.0.

- **Library Doctor keeps every credit.** A field with several values (a FLAC
  with two ARTIST credits) had its whole list replaced by the one corrected
  value. A fix now changes only the value it is about, and undo puts back
  the exact list that was there. Undo also refuses if any value in the
  field changed since the fix. Halo now reads the file back after a
  fix and refuses the fix if the format didn't keep it (Windows Media files
  with several values in one field are left alone).
- **Playlists shared with other players keep what Halo doesn't play.** Pin,
  unpin, rename and describe now change only Halo's own line (and the name)
  in the file; every other byte stays. Adding, removing or moving songs
  rewrites the list with radio and online entries, their tags, other
  players' tags, relative paths and anything past Halo's 100,000-song limit
  still in it. The file also keeps its line endings, its byte-order
  mark, its `#EXTM3U` line with any attributes, and a song listed twice
  keeps both places. A playlist that isn't UTF-8 is written back byte for
  byte.
- **Text from tags is never read as markup.** Every label shows text as
  written, as do tooltips and the playlist names in "Add to playlist", so a
  tag or a playlist name can't make Halo fetch an image from the internet.

## 1.0.0 (2026-11-21)

The first public release.

### Playing music

- A native player for the music on your disk: albums, songs, playlists and
  smart playlists, queue, search. Folders are albums; disc folders join
  their parent.
- **Blend** mixes from one song into the next for eight beats at the
  outgoing tempo, with a bass swap, instead of a fixed crossfade. Gapless
  when Blend is off.
- **Drift** keeps going from your library when the queue runs out, choosing
  songs close in tempo and loudness from another album.
- **Moments** (M) pin the second you are hearing; they show as ticks on the
  seek bar and in their own view.
- **Suggestions** on a playlist offer songs that would fit, worked out on
  this computer.
- **Lost & Found** brings back songs you played often and haven't heard in a
  while. **Library Doctor** proposes tag fixes you approve, each undoable.
- **Live lyrics** (L) from sidecar .lrc files and tags. Looking lyrics up
  online (lrclib.net) is off until you turn it on.

### Sound

- Even loudness: every song measured with EBU R128 and true peak, with a
  lookahead true-peak limiter.
- Resampling with soxr at high precision, a double-precision ten-band EQ,
  dithered 16-bit output.
- Automatic headphone correction from bundled OPRA/AutoEQ data when your
  headphones are recognised.
- Beat detection that works on loud, compressed masters as well as quiet
  ones.

### Visuals

Twelve visuals, drawn from the song itself and in your Omarchy theme's
colours (V cycles them; C holds them still):

- **Halo**: a ring of light in 3D, moved by physics, sending out radiation
  on every beat.
- **Turntable** and **Hologram**: a record player seen from above, photoreal
  or made of light. The album turns on the label; the fader, the gain dial,
  start/stop and the tonearm work by hand.
- **Ring**, **Bars**, **Kaleidoscope**, **Skyline**, **Phosphor**,
  **Pulsar**, **Waterfall**, **Warp** and **Aurora**, lit like a wall of
  LEDs.

### First run, contrast and the bar

- A welcome screen when Halo finds no music, with a folder picker; Halo
  also looks in your desktop's music folder (`XDG_MUSIC_DIR`).
- Filled buttons in every Omarchy theme read at 7:1 (WCAG AAA): the fill is
  adjusted until black or white text on it reaches 7:1.
- **Halo Player**, a bar widget (Omarchy plugin `tiedeyez.halo`): the song
  playing, play/pause, next and previous, and a click to open Halo.
- `packaging/PKGBUILD` builds the tagged release and runs the tests.

### Omarchy

- Follows the Omarchy theme and language live; keyboard first (? shows
  every key).
- MPRIS, so media keys and bar widgets control it.
- A command line for scripts and agents (`halo status --json`, `halo add`,
  `halo analyze`, and more).
- Private by default: no account, no network connection unless you turn on
  lyrics lookups; Halo's files are readable only by you. See DISCLOSURE.md.
