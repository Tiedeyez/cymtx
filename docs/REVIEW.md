# Review notes for the Omarchy Marketplace

What a reviewer will want to check in CymtX, theme by theme. Two things ship
from this repository:

- **CymtX**, a native app (C++ and Qt Quick), installed as an Arch package by
  the user (`packaging/PKGBUILD`). The plugin does not install it.
- **CymtX Player** (`tiedeyez.halo`, `manifest.json`), a bar widget in
  `plugin/` that runs the installed `/usr/bin/cymtx`.

DISCLOSURE.md is the full list of what each one reads, writes, starts and
sends. The plugin itself is two QML/JS files and a string table.

| Theme | CymtX app | CymtX Player widget |
| --- | --- | --- |
| **Network** | None unless the user opens a feature that needs it; DISCLOSURE.md "Network" lists every address. Online lyrics (lrclib.net, off by default), radio (the radio-browser.info directory and the stations played), podcasts (Apple's public search and the feeds subscribed to), a media server the user adds, Spotify (only after the user signs in). Every request goes through `src/net.cpp`: http or https only, a timeout, a size cap (4 MiB by default), at most five redirects and never https to http; a request carrying sign-in headers follows only same-origin redirects; addresses that come from a public listing or feed (radio, podcasts, cover art) and their redirects may not be this computer or a private, link-local or CGNAT address (`Net::publicAddress`): a name is looked up first, every address it gives must be public, and CymtX connects to the address it checked (`Net::openPublic`), so a second DNS answer can't redirect it; multicast, reserved, NAT64 and 6to4 forms of private addresses are refused too. Network audio reaches ffmpeg only through a relay on 127.0.0.1 with a random port and 128-bit path (`src/relay.cpp`); local decoding runs with `-protocol_whitelist file`. The phone remote (off by default) listens on 127.0.0.1 only; it reaches a phone only through `tailscale serve` (never Funnel) after the user presses Share, and every request needs a random token and, on the tailnet, the owner's `Tailscale-User-Login` (`src/phoneremote.cpp`, CSP `default-src 'self'`). From the phone the owner can switch the desktop's Omarchy theme: only a theme folder CymtX itself listed, as one argument to `omarchy-theme-set`, at most every three seconds (`Theme::apply`). No telemetry, no updates. | None. |
| **Privacy and stored data** | State, stats, caches and playlists under `~/.local/state`, `~/.cache`, `~/.local/share` and `~/.config` in `cymtx/` folders (DISCLOSURE.md "What it writes"). The Recap listening history stays local (`listens/`, 0600), can be paused, and Forget deletes any period. The phone app gets titles and covers, never file paths (songs are named by a hash). Text from tags, file names, playlists, stations and feeds is shown as plain text everywhere (`textFormat: Text.PlainText` on every label; a test checks each one; the phone app uses `textContent` only), so markup in a tag fetches nothing. | Keeps nothing. Song text and lyric lines from CymtX are shown as plain text (`textFormat: Text.PlainText`). The cover is the file CymtX already cached, opened only if `status` names an absolute path to a `.jpg` or `.png` (`coverPath` in `plugin/CymtXStatus.js`); a URL or any other path is dropped. |
| **Config changes and consent** | Never edits Omarchy, Hyprland or other apps' config. Writes `~/.config/cymtx/folders` only when the user picks a folder on the welcome screen. | Writes no files and changes no settings. |
| **systemd and services** | None: no units, timers or autostart. | None. |
| **Native binaries and builds** | Built from source by `packaging/PKGBUILD` from the `v1.4.0` tag, with the tag's commit pinned in `_commit` and checked in `prepare()`, so a moved tag fails the build. Tests run in `check()`. No downloaded binaries, no cached artifacts. Spotify's Soloist player is downloaded from Spotify's CDN only when the user asks for Spotify, into `~/.local/share/cymtx/soloist/`; it is unpacked only if it came over https from `soloist-builds.spotifycdn.com` after every redirect (Spotify republishes the archive in place with no checksums, so no hash is pinned; the installed archive's SHA-256 is recorded). The bundled shaders and turntable images are built from files in this repository (`art/`, `tools/`). | No binaries. |
| **Resource bounds** | Control socket: 64 KiB per command, then the connection closes. `cymtx` commands: one deadline and a 16 MiB cap for the reply (`Remote::send`). The permission walk stops after 50,000 entries; analysis reads at most 8 minutes of a song. | Replies over 64 KiB are refused, commands killed after 5 s, one command at a time (the latest waiting action replaces an older one; polls are dropped, not queued), status polled every 2 to 15 s, lyrics once a second only while the player is open and the song has timed lyrics. Tested in `tests/plugin/`. |
| **Removal** | `pacman -Rns cymtx`; README "Remove" lists CymtX's own folders. Nothing else to undo. | Removing the plugin folder is all; it created nothing. |
| **Symlinks and /tmp** | No `/tmp` use: the socket lives only in the private `$XDG_RUNTIME_DIR`, with no fallback. The permission pass opens folders with `O_NOFOLLOW` (`src/safety.h`). `cymtx skill install` refuses a linked folder and won't overwrite a file it didn't write. | No files. |
| **Supply chain** | Arch packages only (Qt 6, TagLib, ffmpeg). No vendored code beyond the headphone data (OPRA/AutoEQ, CC BY-SA 4.0, licence shipped). | Uses only Omarchy's own `qs.Commons`/`qs.Ui`. |
| **Secrets** | None ship. What the user enters stays on this machine in 0600 files: a media server's password or API key (`servers.json`), the Spotify refresh token (`spotify.json`; the client ID is the user's own), the phone remote's token (`phone.json`). Each is sent only to its own service, never on a command line or in logs; the Soloist key is handed over privately. | None. |
| **Privilege** | Runs as the user. Only `makepkg -si` asks for the password, to let pacman install the package the user built. | Runs as the user. |
| **File permissions** | `umask 077` first thing in `main()`; CymtX's own folders corrected to `0700`/`0600` on start (`Safety::makePrivate`). | No files. |

## Processes

| Started by | Program | How |
| --- | --- | --- |
| CymtX | `ffmpeg` (decode, analysis) | `/usr/bin` first, then `PATH` (`Safety::systemTool`), argument list, no shell |
| CymtX | `hyprctl` (focus its window, read rounding) | same, with a timeout |
| CymtX | `ffmpeg` (phone audio), `pw-dump`, `pactl`, `pw-record`, `tar`, `soloist`, `tailscale`, `omarchy-theme-set` | only for the feature that needs each (DISCLOSURE.md "Processes it starts"); same lookup, argument lists, no shell; `pw-record` always with an explicit target |
| Widget | `/usr/bin/cymtx` with `status`, `toggle`, `next`, `previous`, `moment`, `lyrics`, `seek <0-864000>`, `volume <0-100>`, `shuffle\|blend\|drift <on\|off>`, `repeat <off\|all\|one>`, `sleep <1-720\|off>`, `visual <next\|previous>` (each with `--json`), and `cymtx open` | absolute path, no shell; the command list and the check on each value are in `plugin/CymtXStatus.js` (`Commands`, `argv`): a value is a whole number in range or one of the words shown, so no text from a song, a setting or a reply is passed on. Tested in `tests/plugin/status-test.mjs` |

## Checking it

```sh
bin/test                          # i18n check, then 111 Qt tests, offscreen
node tests/plugin/status-test.mjs # the widget's parsing and bounds
tests/plugin/run-widget-test.sh   # the widget in a private, offscreen Quickshell with a stub cymtx
cd packaging && makepkg           # builds the tag, runs the tests, packages
```
