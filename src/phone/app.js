"use strict";
// CymtX on the phone. Everything shown is set with textContent: titles come
// from music files and the network, never markup. Every request stays on
// this page's own address (the token is in it).

// ---------- small helpers ----------
const $ = id => document.getElementById(id);
const PATHS = {
  play: "M8 5v14l11-7z",
  pause: "M6 19h4V5H6v14zm8-14v14h4V5h-4z",
  next: "M6 18l8.5-6L6 6v12zM16 6v12h2V6h-2z",
  prev: "M6 6h2v12H6zm3.5 6l8.5 6V6z",
  back: "M15.4 7.4L14 6l-6 6 6 6 1.4-1.4L10.8 12z",
  down: "M7.4 8.6L12 13.2l4.6-4.6L18 10l-6 6-6-6z",
  up: "M7.4 15.4L12 10.8l4.6 4.6L18 14l-6-6-6 6z",
  close: "M19 6.4L17.6 5 12 10.6 6.4 5 5 6.4 10.6 12 5 17.6 6.4 19 12 13.4 17.6 19 19 17.6 13.4 12z",
  more: "M12 8a2 2 0 1 0 0-4 2 2 0 0 0 0 4zm0 2a2 2 0 1 0 0 4 2 2 0 0 0 0-4zm0 6a2 2 0 1 0 0 4 2 2 0 0 0 0-4z",
  library: "M20 2H8a2 2 0 0 0-2 2v12a2 2 0 0 0 2 2h12a2 2 0 0 0 2-2V4a2 2 0 0 0-2-2zm-2 5h-3v5.5a2.5 2.5 0 1 1-1-2V5h4v2zM4 6H2v14a2 2 0 0 0 2 2h14v-2H4V6z",
  playlist: "M3 10h11v2H3zm0-4h11v2H3zm0 8h7v2H3zm13-1v8l6-4z",
  radio: "M3.24 6.15C2.51 6.43 2 7.17 2 8v12a2 2 0 0 0 2 2h16a2 2 0 0 0 2-2V8c0-1.11-.89-2-2-2H8.3l8.26-3.34L15.88 1 3.24 6.15zM7 20a3 3 0 1 1 0-6 3 3 0 0 1 0 6zm13-8h-2v-2h-2v2H4V8h16v4z",
  podcast: "M12 14a3 3 0 0 0 3-3V5a3 3 0 0 0-6 0v6a3 3 0 0 0 3 3zm5.3-3a5.3 5.3 0 0 1-10.6 0H5a7 7 0 0 0 6 6.9V21h2v-3.1a7 7 0 0 0 6-6.9h-1.7z",
  settings: "M3 17v2h6v-2H3zM3 5v2h10V5H3zm10 16v-2h8v-2h-8v-2h-2v6h2zM7 9v2H3v2h4v2h2V9H7zm14 4v-2H11v2h10zm-6-4h2V7h4V5h-4V3h-2v6z",
  shuffle: "M10.6 9.2L5.4 4 4 5.4l5.2 5.2 1.4-1.4zM14.5 4l2 2L4 18.6 5.4 20 18 7.5l2 2V4h-5.5zm.3 9.4l-1.4 1.4 3.1 3.1-2 2H20v-5.5l-2 2-3.2-3z",
  repeat: "M7 7h10v3l4-4-4-4v3H5v6h2V7zm10 10H7v-3l-4 4 4 4v-3h12v-6h-2v4z",
  star: "M12 17.3l6.2 3.7-1.6-7L22 9.2l-7.2-.6L12 2 9.2 8.6 2 9.2 7.4 14l-1.6 7z",
  starOutline: "M22 9.2l-7.2-.6L12 2 9.2 8.6 2 9.2 7.4 14l-1.6 7L12 17.3l6.2 3.7-1.6-7L22 9.2zM12 15.4l-3.8 2.3 1-4.3-3.3-2.9 4.4-.4L12 6.1l1.7 4.1 4.4.4-3.3 2.9 1 4.3-3.8-2.4z",
};
function icon(name) {
  const svg = document.createElementNS("http://www.w3.org/2000/svg", "svg");
  svg.setAttribute("viewBox", "0 0 24 24");
  svg.setAttribute("aria-hidden", "true");
  const p = document.createElementNS("http://www.w3.org/2000/svg", "path");
  p.setAttribute("d", PATHS[name]);
  svg.append(p);
  return svg;
}
function setIcon(el, name) { el.replaceChildren(icon(name), ...[...el.children].filter(c => c.tagName !== "svg")); }
function h(tag, props, ...kids) {
  const el = document.createElement(tag);
  for (const [k, v] of Object.entries(props || {})) {
    if (v === undefined || v === null || v === false) continue;
    if (k === "class") el.className = v;
    else if (k === "text") el.textContent = v;
    else if (k.startsWith("on")) el.addEventListener(k.slice(2), v);
    else el.setAttribute(k, v === true ? "" : v);
  }
  for (const kid of kids.flat()) if (kid !== null && kid !== undefined && kid !== false) el.append(kid);
  return el;
}
const clock = s => {
  s = Math.max(0, Math.floor(s || 0));
  const hrs = Math.floor(s / 3600), m = Math.floor(s / 60) % 60, sec = String(s % 60).padStart(2, "0");
  return hrs ? `${hrs}:${String(m).padStart(2, "0")}:${sec}` : `${m}:${sec}`;
};
const coverUrl = (id, size) => id ? `api/cover?id=${encodeURIComponent(id)}${size ? "&size=" + size : ""}` : "";
function art(id, letterOf, cls) {
  // A cover, or the first letter on a plain tile when there is none.
  const letter = (letterOf || "?").trim().charAt(0).toUpperCase() || "?";
  if (!id) return h("span", { class: cls + " letter", "aria-hidden": "true", text: letter });
  const img = h("img", { class: cls, alt: "", loading: "lazy", decoding: "async", src: coverUrl(id, 256) });
  img.onerror = () => img.replaceWith(h("span", { class: cls + " letter", "aria-hidden": "true", text: letter }));
  return img;
}
let toastTimer = 0;
function toast(text) {
  const t = $("toast");
  t.textContent = text;
  t.classList.add("show");
  clearTimeout(toastTimer);
  toastTimer = setTimeout(() => t.classList.remove("show"), 2200);
}

// ---------- talking to CymtX ----------
async function get(path) {
  const r = await fetch(path, { cache: "no-store" });
  if (!r.ok) throw new Error(String(r.status));
  return r.json();
}
async function post(cmd, body) {
  try {
    const r = await fetch("api/" + cmd, {
      method: "POST", headers: { "Content-Type": "application/json" }, body: JSON.stringify(body || {}),
    });
    if (!r.ok) throw new Error(String(r.status));
    setTimeout(refresh, 150);
    return true;
  } catch (e) {
    toast("CymtX didn't answer.");
    return false;
  }
}
const send = (cmd, value) => post(cmd, { value });

// ---------- state ----------
let status = {}, onPhone = false, userPaused = false, retry = 0, stuck = 0, coverKey = "", queueKey = "", seeking = false;
let albums = null, albumsAt = 0, streamName = "";
const audio = $("audio");

// ---------- navigation ----------
const TABS = [
  { id: "library", label: "Library", icon: "library" },
  { id: "playlists", label: "Playlists", icon: "playlist" },
  { id: "radio", label: "Radio", icon: "radio" },
  { id: "podcasts", label: "Podcasts", icon: "podcast" },
  { id: "settings", label: "Settings", icon: "settings" },
];
const stacks = Object.fromEntries(TABS.map(t => [t.id, [{ view: t.id }]]));
const scrolls = {};
let tab = "library", libraryMode = "albums", albumSort = "added", libraryQuery = "";

function buildTabs() {
  $("tabs").replaceChildren(...TABS.map(t => {
    const b = h("button", { "data-tab": t.id, onclick: () => (tab === t.id ? popToRoot() : switchTab(t.id)) },
      icon(t.icon), h("span", { text: t.label }));
    return b;
  }));
}
function current() { const s = stacks[tab]; return s[s.length - 1]; }
function remember() { scrolls[tab + stacks[tab].length] = window.scrollY; }
function switchTab(id) { remember(); tab = id; render(true); }
function push(route) { remember(); stacks[tab].push(route); render(); window.scrollTo(0, 0); }
function pop() { if (stacks[tab].length > 1) { stacks[tab].pop(); render(true); } }
function popToRoot() { remember(); stacks[tab].length = 1; render(); window.scrollTo(0, 0); }
$("back").onclick = pop;

let renderToken = 0;
async function render(restore) {
  const token = ++renderToken;
  for (const b of $("tabs").children) b.setAttribute("aria-current", b.dataset.tab === tab ? "page" : "false");
  const route = current();
  $("back").hidden = stacks[tab].length < 2;
  const view = $("view");
  // The pixel loader, only if the view takes a moment.
  const slow = setTimeout(() => { if (token === renderToken) view.replaceChildren(V.loader()); }, 180);
  try {
    const content = await VIEWS[route.view](route);
    clearTimeout(slow);
    if (token !== renderToken) return;
    view.replaceChildren(content);
  } catch (e) {
    clearTimeout(slow);
    if (token !== renderToken) return;
    view.replaceChildren(h("p", { class: "empty", text: "Can't reach CymtX. Is it running, with the phone remote on?" }));
  }
  if (restore) window.scrollTo(0, scrolls[tab + stacks[tab].length] || 0);
}
function heading(text) { $("heading").textContent = text; document.title = text + " · CymtX"; }

// ---------- songs: rows and actions ----------
function songRow(t, i, list, opts) {
  const row = h("li", {},
    h("button", { class: "row", onclick: () => playSongs(opts.album ? { album: opts.album } : { ids: list.map(x => x.id) }, i) },
      opts.numbers ? h("span", { class: "num", text: t.number ? String(t.number) : "" }) : art(t.cover, t.title, "thumb"),
      h("span", { class: "body" },
        h("span", { class: "t", text: t.title }),
        h("span", { class: "s", text: [opts.numbers ? null : t.artist, opts.numbers ? null : t.album, clock(t.duration)].filter(Boolean).join(" · ") })),
      h("span", { class: "icon small-btn", role: "button", "aria-label": "More for " + t.title,
        onclick: e => { e.stopPropagation(); songActions(t); } }, icon("more"))));
  return row;
}
async function playSongs(what, start, shuffle) {
  if (await post("playSongs", { ...what, start: start || 0, shuffle: !!shuffle })) toast("Playing");
}
function sheet(title, items) {
  $("actionsTitle").textContent = title;
  $("actionsList").replaceChildren(...items);
  $("actions").hidden = false;
  const first = $("actionsList").querySelector("button");
  if (first) first.focus();
}
function closeSheet() { $("actions").hidden = true; }
$("actionsCancel").onclick = closeSheet;
$("actions").onclick = e => { if (e.target === $("actions")) closeSheet(); };
const action = (label, fn) => h("button", { text: label, onclick: () => { closeSheet(); fn(); } });

function songActions(t) {
  sheet(t.title + (t.artist ? " · " + t.artist : ""), [
    action("Play next", async () => (await post("playNext", { ids: [t.id] })) && toast("Plays next")),
    action("Add to queue", async () => (await post("enqueue", { ids: [t.id] })) && toast("Added to the queue")),
    action("Add to a playlist…", () => addToPlaylist([t.id])),
  ]);
}
function albumActions(a) {
  sheet(a.title, [
    action("Play", () => playSongs({ album: a.id }, 0)),
    action("Shuffle", () => playSongs({ album: a.id }, 0, true)),
    action("Play next", async () => (await post("playNext", { album: a.id })) && toast("Plays next")),
    action("Add to queue", async () => (await post("enqueue", { album: a.id })) && toast("Added to the queue")),
  ]);
}
async function addToPlaylist(ids) {
  let lists = [];
  try { lists = (await get("api/playlists")).playlists.filter(p => !p.smart); } catch (e) { /* offline */ }
  const name = h("input", { placeholder: "New playlist name", maxlength: "120", "aria-label": "New playlist name" });
  sheet("Add to a playlist", [
    ...lists.map(p => action(p.name, async () => (await post("playlistAdd", { id: p.id, ids })) && toast("Added to " + p.name))),
    name,
    h("button", { text: "Make a new playlist", onclick: async () => {
      closeSheet();
      if (await post("playlistAdd", { name: name.value, ids })) toast("Playlist made");
    } }),
  ]);
}

// ---------- views ----------
const VIEWS = {
  async library() {
    heading("Library");
    const wrap = h("div", {});
    // Recap: last month's in the first week of a month, this month's after.
    const now = new Date();
    const recapKey = now.getDate() <= 7
      ? (d => d.getFullYear() + "-" + String(d.getMonth() + 1).padStart(2, "0"))(new Date(now.getFullYear(), now.getMonth() - 1, 1))
      : "";
    wrap.append(h("button", { class: "recapBanner", onclick: () => push({ view: "recap", kind: "month", key: recapKey }) },
      h("strong", { text: "Your Recap" }),
      h("span", { text: "Your listening by month, quarter and year, worked out on your computer." })));
    const search = h("input", { class: "search", type: "search", placeholder: "Search your music", value: libraryQuery,
      "aria-label": "Search your music", enterkeyhint: "search" });
    const seg = h("div", { class: "segments", role: "group", "aria-label": "Show" },
      ...[["albums", "Albums"], ["artists", "Artists"], ["songs", "Songs"]].map(([m, label]) =>
        h("button", { "aria-pressed": String(libraryMode === m), text: label,
          onclick: () => { libraryMode = m; render(); } })));
    const body = h("div", {});
    wrap.append(search, seg, body);
    let timer = 0;
    search.oninput = () => { libraryQuery = search.value; clearTimeout(timer); timer = setTimeout(fill, 250); };
    async function fill() {
      const q = libraryQuery.trim().toLowerCase();
      if (libraryMode === "songs") {
        if (!q) { body.replaceChildren(h("p", { class: "empty", text: "Type to find songs by title, artist or album." })); return; }
        const d = await get("api/search?q=" + encodeURIComponent(q));
        if (q !== libraryQuery.trim().toLowerCase()) return;
        body.replaceChildren(d.tracks.length ? h("ol", { class: "list" }, d.tracks.map((t, i) => songRow(t, i, d.tracks, {})))
          : h("p", { class: "empty", text: "No songs match." }));
        return;
      }
      const all = await loadAlbums();
      const match = a => !q || (a.title + " " + a.artist).toLowerCase().includes(q);
      if (libraryMode === "artists") {
        const by = new Map();
        for (const a of all.filter(match)) {
          const k = a.artist || "Unknown artist";
          if (!by.has(k)) by.set(k, []);
          by.get(k).push(a);
        }
        const names = [...by.keys()].sort((x, y) => x.localeCompare(y, undefined, { sensitivity: "base" }));
        body.replaceChildren(names.length ? h("ol", { class: "list" }, names.map(n => h("li", {},
          h("button", { class: "row", onclick: () => push({ view: "artist", name: n }) },
            art(by.get(n)[0].id, n, "thumb"),
            h("span", { class: "body" }, h("span", { class: "t", text: n }),
              h("span", { class: "s", text: by.get(n).length === 1 ? "1 album" : by.get(n).length + " albums" }))))))
          : h("p", { class: "empty", text: all.length ? "No artists match." : "Your library is empty." }));
        return;
      }
      const sorts = {
        added: (a, b) => b.added - a.added,
        artist: (a, b) => a.artist.localeCompare(b.artist, undefined, { sensitivity: "base" }) || a.year - b.year,
        title: (a, b) => a.title.localeCompare(b.title, undefined, { sensitivity: "base" }),
        year: (a, b) => b.year - a.year,
      };
      const list = all.filter(match).sort(sorts[albumSort]);
      const sort = h("select", { "aria-label": "Sort albums" },
        ...[["added", "Recently added"], ["artist", "Artist"], ["title", "Title"], ["year", "Year"]].map(([v, label]) =>
          h("option", { value: v, selected: v === albumSort, text: label })));
      sort.onchange = () => { albumSort = sort.value; fill(); };
      const grid = h("div", { class: "grid" });
      body.replaceChildren(h("div", { class: "bar" }, sort, h("span", { class: "muted small", text: list.length + " albums" })), grid);
      if (!list.length) { grid.replaceWith(h("p", { class: "empty", text: all.length ? "No albums match." : "Your library is empty." })); return; }
      albumGrid(grid, list);
    }
    await fill();
    return wrap;
  },

  async artist(route) {
    heading(route.name);
    const list = (await loadAlbums()).filter(a => (a.artist || "Unknown artist") === route.name).sort((a, b) => a.year - b.year);
    const grid = h("div", { class: "grid" });
    albumGrid(grid, list);
    return grid;
  },

  async album(route) {
    const d = await get("api/album?id=" + encodeURIComponent(route.id));
    const a = d.album;
    heading(a.title);
    return h("div", {},
      h("div", { class: "hero" }, art(a.id, a.title, "art"),
        h("div", {}, h("h2", { text: a.title }), h("p", { text: [a.artist, a.year || null].filter(Boolean).join(" · ") }),
          h("p", { class: "small", text: `${d.tracks.length} songs · ${clock(a.duration)}` }))),
      h("div", { class: "buttons" },
        h("button", { class: "pill primary", onclick: () => playSongs({ album: a.id }, 0) }, icon("play"), h("span", { text: "Play" })),
        h("button", { class: "pill", onclick: () => playSongs({ album: a.id }, 0, true) }, icon("shuffle"), h("span", { text: "Shuffle" })),
        h("button", { class: "icon", "aria-label": "More for this album", onclick: () => albumActions(a) }, icon("more"))),
      h("ol", { class: "list" }, d.tracks.map((t, i) => songRow(t, i, d.tracks, { album: a.id, numbers: true }))));
  },

  async recap(route) {
    const kind = route.kind || "month";
    const r = await get(`api/recap?kind=${kind}&key=${encodeURIComponent(route.key || "")}`);
    heading("Recap");
    const go = (k, key) => { route.kind = k; route.key = key || ""; render(); };
    const n = v => Number(v || 0).toLocaleString();
    const dayName = iso => iso ? new Date(iso + "T12:00:00").toLocaleDateString(undefined, { weekday: "long", month: "long", day: "numeric" }) : "";
    const card = (cls, ...kids) => h("section", { class: "rcard " + cls }, ...kids);
    const list = (title, items) => items && items.length ? card("", h("h3", { text: title }),
      h("ol", { class: "rlist" }, items.map((t, i) => h("li", {},
        h("span", { class: "rank", text: String(i + 1) }), art(t.cover, t.name, "thumb"),
        h("span", { class: "body" }, h("span", { class: "t", text: t.name }),
          h("span", { class: "s", text: [t.sub, t.plays + " plays"].filter(Boolean).join(" · ") })))))) : null;
    const parts = [
      h("div", { class: "segments", role: "group", "aria-label": "Period" },
        ...[["month", "Month"], ["quarter", "Quarter"], ["year", "Year"], ["all", "All time"]].map(([k, label]) =>
          h("button", { "aria-pressed": String(kind === k), text: label, onclick: () => go(k, "") }))),
      h("div", { class: "rnav" },
        h("button", { class: "icon", "aria-label": "Earlier", disabled: !r.previous, onclick: () => go(kind, r.previous) }, icon("back")),
        h("strong", { text: r.label + (r.complete || kind === "all" ? "" : " (so far)") }),
        h("button", { class: "icon flip", "aria-label": "Later", disabled: !r.next, onclick: () => go(kind, r.next) }, icon("back"))),
    ];
    if (!r.eligible) {
      parts.push(card("", h("h3", { text: "Not enough listening yet" }),
        h("p", { class: "muted", text: `A recap starts at an hour of listening. So far: ${n(r.minutes)} minutes.` })));
      return h("div", {}, ...parts);
    }
    parts.push(
      card("rhero", h("p", { text: "Minutes listened" }), h("div", { class: "huge", text: n(r.minutes) }),
        h("p", { text: [`${n(r.plays)} plays`, `${r.days} days`, r.streak > 1 ? `${r.streak} days in a row` : null].filter(Boolean).join(" · ") }),
        r.change !== undefined ? h("p", { text: r.change >= 0 ? `${r.change}% more than ${r.previousLabel}` : `${-r.change}% less than ${r.previousLabel}` }) : null),
      card("persona", h("p", { text: "Your listening persona" }), h("div", { class: "big", text: r.persona.name }), h("p", { text: r.persona.why })),
      list("Top songs", r.songs), list("Top artists", r.artists), list("Top albums", r.albums),
      r.intro ? card("", h("h3", { text: "The first song" }), h("div", { class: "big", text: r.intro.title }),
        h("p", { class: "muted", text: [r.intro.artist, dayName(r.intro.date)].filter(Boolean).join(" · ") })) : null,
      r.peakDay ? card("", h("h3", { text: "Your biggest day" }), h("div", { class: "big", text: dayName(r.peakDay.date) }),
        h("p", { class: "muted", text: `${r.peakDay.minutes} minutes` + (r.peakDay.song ? `, mostly ${r.peakDay.song.title}` : "") })) : null,
      r.onRepeat ? card("", h("h3", { text: "On repeat" }), h("div", { class: "big", text: r.onRepeat.title }),
        h("p", { class: "muted", text: `${r.onRepeat.plays} times on ${dayName(r.onRepeat.date)}` })) : null,
      r.discoveries && r.discoveries.count ? card("", h("h3", { text: "New to you" }), h("div", { class: "big", text: `${r.discoveries.count} artists` }),
        h("p", { class: "muted", text: r.discoveries.artists.map(a => a.name).join(" · ") })) : null,
      r.tempo ? card("", h("h3", { text: "Your tempo" }), h("div", { class: "big", text: `${r.tempo} BPM` }),
        h("p", { class: "muted", text: "The average beat of what you played" })) : null,
      r.genres && r.genres.length ? card("", h("h3", { text: "Top genres" }),
        h("p", { class: "muted", text: r.genres.map(g => `${g.name} ${g.share}%`).join(" · ") })) : null,
      clockCard(r.clock),
      r.radio && r.radio.minutes ? card("", h("h3", { text: "Radio" }),
        h("div", { class: "big", text: r.radio.countryCount > 1 ? `${r.radio.countryCount} countries` : `${r.radio.minutes} minutes` }),
        h("p", { class: "muted", text: r.radio.countries.map(c => c.name).join(" · ") }),
        r.radio.stations.length ? h("p", { class: "muted", text: "Most heard: " + r.radio.stations[0].name }) : null) : null,
      r.podcasts && r.podcasts.minutes ? card("", h("h3", { text: "Podcasts" }), h("div", { class: "big", text: `${r.podcasts.minutes} minutes` }),
        h("p", { class: "muted", text: r.podcasts.shows.map(s => s.name).join(" · ") })) : null,
      h("div", { class: "buttons" },
        r.songs.length ? h("button", { class: "pill primary", text: "Make a playlist", onclick: async () => {
          if (await post("recapPlaylist", { kind, key: r.key })) toast("Playlist made: Recap · " + r.label);
        } }) : null),
      h("p", { class: "note", text: "Worked out on your computer from the listening history CymtX keeps there. Screenshot a card to share it." }));
    return h("div", {}, ...parts.filter(Boolean));
  },

  async playlists() {
    heading("Playlists");
    const d = await get("api/playlists");
    if (!d.playlists.length) return h("p", { class: "empty", text: "No playlists yet. Make one from any song's ⋯ menu." });
    return h("ol", { class: "list" }, d.playlists.map(p => h("li", {},
      h("button", { class: "row", onclick: () => push({ view: "playlist", id: p.id, name: p.name }) },
        h("span", { class: "thumb letter", "aria-hidden": "true" }, icon("playlist")),
        h("span", { class: "body" }, h("span", { class: "t", text: p.name }),
          h("span", { class: "s", text: (p.smart ? "Smart · " : "") + (p.count === 1 ? "1 song" : p.count + " songs") }))))));
  },

  async playlist(route) {
    heading(route.name);
    const d = await get("api/playlist?id=" + encodeURIComponent(route.id));
    return h("div", {},
      h("div", { class: "buttons" },
        h("button", { class: "pill primary", onclick: () => playSongs({ playlist: route.id }, 0) }, icon("play"), h("span", { text: "Play" })),
        h("button", { class: "pill", onclick: () => playSongs({ playlist: route.id }, 0, true) }, icon("shuffle"), h("span", { text: "Shuffle" }))),
      d.tracks.length ? h("ol", { class: "list" }, d.tracks.map((t, i) => songRow(t, i, d.tracks, {})))
        : h("p", { class: "empty", text: "This playlist is empty." }));
  },

  async radio() {
    heading("Radio");
    let d = await get("api/radio");
    if (!d.stations.length && !d.busy && !d.query) { send("radioSearch", ""); d.busy = true; }
    const wrap = h("div", {});
    const search = h("input", { class: "search", type: "search", placeholder: "Search 50,000 stations", value: d.query || "",
      "aria-label": "Search radio stations", enterkeyhint: "search" });
    search.onkeydown = async e => {
      if (e.key !== "Enter") return;
      search.blur();
      await send("radioSearch", search.value);
      poll();
    };
    const body = h("div", {});
    const trip = h("div", { class: "trip" });
    wrap.append(trip, search, body);
    function drawTrip(r) {
      const minutes = h("select", { "aria-label": "How long each stop lasts" },
        ...[[5, "5 min a stop"], [10, "10 min a stop"], [20, "20 min a stop"], [30, "30 min a stop"], [0, "Until I skip"]]
          .map(([v, label]) => h("option", { value: String(v), selected: v === r.minutes, text: label })));
      minutes.onchange = () => send("radioTravelMinutes", Number(minutes.value));
      trip.replaceChildren(
        h("div", { class: "tripText" },
          h("strong", { text: "Around the world" }),
          h("span", { class: "muted small", text: r.traveling
            ? (r.place ? `Now in ${r.place}. Next takes you to another country.` : "Picking a country…")
            : "A well-loved station from a different country at every stop." })),
        h("div", { class: "tripRow" },
          h("button", { class: "pill" + (r.traveling ? "" : " primary"), text: r.traveling ? "Stop travelling" : "Travel",
            onclick: async () => { await send("radioTravel", !r.traveling); setTimeout(poll, 300); } }),
          minutes));
    }
    const row = s => h("li", {}, h("button", { class: "row", onclick: async () => (await send("radioPlay", s.uuid)) && toast("Tuning in to " + s.name) },
      h("span", { class: "thumb letter", "aria-hidden": "true", text: s.name.charAt(0).toUpperCase() }),
      h("span", { class: "body" }, h("span", { class: "t", text: s.name }),
        h("span", { class: "s", text: [s.country, (s.tags || []).slice(0, 2).join(", "), s.codec && s.bitrate ? s.codec + " " + s.bitrate + "k" : s.codec].filter(Boolean).join(" · ") })),
      h("span", { class: "icon small-btn star" + (s.favourite ? " on" : ""), role: "button",
        "aria-label": (s.favourite ? "Unstar " : "Star ") + s.name, "aria-pressed": String(!!s.favourite),
        onclick: async e => { e.stopPropagation(); await send("radioStar", s.uuid); draw(await get("api/radio")); } },
        icon(s.favourite ? "star" : "starOutline"))));
    function draw(r) {
      drawTrip(r);
      const parts = [];
      if (r.favourites.length) parts.push(h("h2", { class: "section", text: "Favourites" }), h("ol", { class: "list" }, r.favourites.map(row)));
      if (r.recent.length) parts.push(h("h2", { class: "section", text: "Recently played" }), h("ol", { class: "list" }, r.recent.slice(0, 8).map(row)));
      parts.push(h("h2", { class: "section", text: r.query ? `Stations for “${r.query}”` : "Popular now" }));
      if (r.busy && !r.stations.length) parts.push(h("p", { class: "empty", text: "Looking…" }));
      else if (r.error) parts.push(h("p", { class: "empty", text: r.error }));
      else if (!r.stations.length) parts.push(h("p", { class: "empty", text: "No stations found." }));
      else parts.push(h("ol", { class: "list" }, r.stations.map(row)));
      body.replaceChildren(...parts);
    }
    async function poll() {
      for (let i = 0; i < 30; i++) {
        const r = await get("api/radio");
        if (current().view !== "radio") return;
        draw(r);
        if (!r.busy && !(r.traveling && !r.place)) return;
        await new Promise(res => setTimeout(res, 600));
      }
    }
    draw(d);
    if (d.busy) poll();
    return wrap;
  },

  async podcasts() {
    heading("Podcasts");
    const d = await get("api/podcasts");
    const wrap = h("div", {});
    const search = h("input", { class: "search", type: "search", placeholder: "Find a podcast", "aria-label": "Find a podcast", enterkeyhint: "search" });
    const found = h("div", {});
    search.onkeydown = async e => {
      if (e.key !== "Enter" || !search.value.trim()) return;
      search.blur();
      found.replaceChildren(h("p", { class: "empty", text: "Looking…" }));
      await send("podcastSearch", search.value);
      for (let i = 0; i < 30; i++) {
        await new Promise(res => setTimeout(res, 600));
        const r = await get("api/podcasts");
        if (!r.busy) { drawResults(r); return; }
      }
    };
    function drawResults(r) {
      if (!r.results.length) { found.replaceChildren(h("p", { class: "empty", text: r.error || "No podcasts found." })); return; }
      found.replaceChildren(h("h2", { class: "section", text: "Found" }), h("ol", { class: "list" }, r.results.map(p => h("li", {},
        h("div", { class: "row" }, art(p.cover, p.title, "thumb"),
          h("span", { class: "body" }, h("span", { class: "t", text: p.title }), h("span", { class: "s", text: [p.author, p.genre].filter(Boolean).join(" · ") })),
          h("button", { class: "pill", text: "Subscribe", onclick: async e => {
            if (await send("podcastSubscribe", p.feed)) { e.target.textContent = "Added"; e.target.disabled = true; toast("Subscribed to " + p.title); }
          } }))))));
    }
    wrap.append(search, found);
    if (d.latest.length) wrap.append(h("h2", { class: "section", text: "New episodes" }), h("ol", { class: "list" }, d.latest.slice(0, 30).map(episodeRow)));
    wrap.append(h("h2", { class: "section", text: "Shows" }));
    wrap.append(d.shows.length ? h("ol", { class: "list" }, d.shows.map(s => h("li", {},
      h("button", { class: "row", onclick: () => push({ view: "show", id: s.id, name: s.title }) }, art(s.cover, s.title, "thumb"),
        h("span", { class: "body" }, h("span", { class: "t", text: s.title }),
          h("span", { class: "s", text: [s.author, s.unplayed ? s.unplayed + " new" : null].filter(Boolean).join(" · ") }))))))
      : h("p", { class: "empty", text: "No shows yet. Find one above." }));
    return wrap;
  },

  async show(route) {
    heading(route.name);
    const d = await get("api/podcasts?id=" + encodeURIComponent(route.id));
    return h("div", {},
      h("div", { class: "buttons" },
        h("button", { class: "pill", text: "Unsubscribe", onclick: async () => { if (await send("podcastUnsubscribe", route.id)) { toast("Unsubscribed"); pop(); } } })),
      d.episodes.length ? h("ol", { class: "list" }, d.episodes.map(episodeRow)) : h("p", { class: "empty", text: "No episodes." }));
  },

  async settings() {
    heading("Settings");
    const s = (await get("api/status")).status;
    const sw = (label, key, cmd) => {
      const b = h("button", { class: "switch", role: "switch", "aria-checked": String(!!s[key]), "aria-label": label });
      b.onclick = async () => { const on = b.getAttribute("aria-checked") !== "true"; b.setAttribute("aria-checked", String(on)); await send(cmd, on); };
      return h("div", { class: "setting" }, h("span", { text: label }), b);
    };
    const select = (label, options, value, fn) => {
      const el = h("select", { "aria-label": label }, ...options.map(([v, text]) => h("option", { value: String(v), selected: String(v) === String(value), text })));
      el.onchange = () => fn(el.value);
      return h("div", { class: "setting" }, h("span", { text: label }), el);
    };
    const sleepLeft = s.sleep > 0 ? ` (${Math.ceil(s.sleep / 60)} min left)` : "";
    return h("div", {},
      V.wordmark("CYMTX", 6, motion()),
      h("h2", { class: "section", text: "Play on" }),
      h("div", { class: "where", role: "group", "aria-label": "Play on" },
        h("button", { class: onPhone ? "on" : "", text: "This phone", onclick: () => { playHere(); setTimeout(render, 400); } }),
        h("button", { class: onPhone ? "" : "on", text: "Computer", onclick: () => { playThere(); setTimeout(render, 400); } })),
      h("p", { class: "note", text: "On this phone, CymtX's own mix (crossfades and EQ included) streams over your tailnet, about two seconds behind the buttons. Spotify and followed apps stay on the computer." }),
      h("h2", { class: "section", text: "Playback" }),
      h("div", { class: "group" },
        sw("Shuffle", "shuffle", "shuffle"),
        select("Repeat", [[0, "Off"], [1, "All"], [2, "One"]], { off: 0, all: 1, one: 2 }[s.repeat] || 0, v => send("repeat", Number(v))),
        sw("Blend (DJ crossfades)", "blend", "blend"),
        sw("Even loudness", "normalize", "normalize"),
        sw("Mono", "mono", "mono"),
        select("Speed", [[0.5, "0.5×"], [0.75, "0.75×"], [1, "1×"], [1.25, "1.25×"], [1.5, "1.5×"], [2, "2×"]], s.speed || 1, v => send("speed", Number(v))),
        select("Equalizer", [["", "Off"], ...(s.eqPresets || []).map(p => [p, p])], s.eq ? s.eqPreset : "", v => send("eq", v)),
        select("Sleep timer" + sleepLeft, [[0, "Off"], [15, "15 min"], [30, "30 min"], [45, "45 min"], [60, "1 hour"], [90, "90 min"]], 0,
          v => send("sleep", Number(v)).then(() => toast(Number(v) ? "Sleeping in " + v + " min" : "Sleep timer off")))),
      h("h2", { class: "section", text: "Theme" }),
      themePicker(),
      h("p", { class: "note", text: "The computer's Omarchy theme. CymtX here and on the computer follows it; picking one here switches the whole computer." }),
      h("h2", { class: "section", text: "Look" }),
      h("div", { class: "group" },
        select("Visual", [["off", "Off (the cover)"], ...V.MODES.map(m => [m.id, m.name])], visualMode, v => setVisual(v, false))),
      h("p", { class: "note", text: "Tap the cover in Now Playing to change it. The music is measured on the computer and sent as a few numbers, so the visual costs this phone little. It holds still with Reduce Motion on, or with Calm on in CymtX." }),
      h("h2", { class: "section", text: "On your Home Screen" }),
      h("p", { class: "note", text: "In Safari, tap Share, then Add to Home Screen. CymtX opens full screen, and keeps playing with the screen locked." }),
      h("p", { class: "note", text: `${(s.library || {}).songs || 0} songs · ${(s.library || {}).albums || 0} albums on your computer.` }));
  },
};

// Every Omarchy theme on the computer, as swatches in its own colours.
function themePicker() {
  const grid = h("div", { class: "themes", role: "group", "aria-label": "Theme" },
    h("p", { class: "empty", text: "Loading themes…" }));
  let busy = false;
  get("api/themes").then(d => {
    const list = d.themes || [];
    if (!list.length) { grid.replaceChildren(h("p", { class: "empty", text: "No Omarchy themes on the computer." })); return; }
    grid.replaceChildren(...list.map(t => {
      const b = h("button", { class: "theme", "aria-pressed": String(!!t.current), "aria-label": t.name + (t.current ? ", current" : "") },
        h("span", { class: "swatch" }, h("i", {}), h("b", {})),
        h("span", { class: "name", text: t.name }));
      // The theme's own colours, only ever #rrggbb from the computer.
      const hex = c => window.CymtxLook.hexOf(c) || "#000000";
      b.querySelector(".swatch").style.background = hex(t.background);
      b.querySelector(".swatch i").style.background = hex(t.accent);
      b.querySelector(".swatch b").style.background = hex(t.foreground);
      b.onclick = async () => {
        if (busy || t.current) return;
        busy = true;
        for (const other of grid.querySelectorAll(".theme")) other.setAttribute("aria-pressed", String(other === b));
        if (await post("theme", { value: t.id })) toast("Switching the computer to " + t.name);
        else render(true);
        setTimeout(() => { busy = false; }, 3000);
      };
      return b;
    }));
  }).catch(() => grid.replaceChildren(h("p", { class: "empty", text: "Couldn't load the themes." })));
  return grid;
}

function clockCard(clock) {
  if (!clock || !clock.some(v => v > 0)) return null;
  const peak = Math.max(...clock, 1);
  const bars = h("div", { class: "clock", role: "img", "aria-label": "Minutes by hour of the day" });
  clock.forEach(v => { const b = h("span", {}); b.style.height = Math.max(3, Math.round(100 * v / peak)) + "%"; bars.append(b); });
  return h("section", { class: "rcard" }, h("h3", { text: "When you listen" }), bars,
    h("div", { class: "clockAxis" }, ...["0:00", "6:00", "12:00", "18:00", "23:00"].map(t => h("span", { text: t }))));
}

function albumGrid(grid, list) {
  // Draws as you scroll: a big library stays quick.
  let shown = 0;
  const step = 60;
  const sentinel = h("div", { "aria-hidden": "true" });
  const more = () => {
    const end = Math.min(list.length, shown + step);
    for (; shown < end; shown++) {
      const a = list[shown];
      grid.append(h("button", { class: "tile", onclick: () => push({ view: "album", id: a.id }), "aria-label": `${a.title} by ${a.artist}` },
        art(a.id, a.title, "art"), h("span", { class: "t", text: a.title }), h("span", { class: "s", text: a.artist })));
    }
    if (shown < list.length) grid.after(sentinel); else sentinel.remove();
  };
  const io = new IntersectionObserver(es => { if (es.some(e => e.isIntersecting)) more(); }, { rootMargin: "800px" });
  io.observe(sentinel);
  more();
}
async function loadAlbums() {
  if (!albums || Date.now() - albumsAt > 5 * 60 * 1000) {
    albums = (await get("api/albums")).albums;
    albumsAt = Date.now();
  }
  return albums;
}
function meter(fraction) {
  const fill = h("span", {});
  fill.style.width = Math.round(fraction * 100) + "%";  // CSSOM: allowed by the page's style-src 'self'
  return h("span", { class: "meter" }, fill);
}
function episodeRow(e) {
  const date = e.published ? new Date(e.published).toLocaleDateString(undefined, { month: "short", day: "numeric" }) : "";
  return h("li", {}, h("button", { class: "row", onclick: async () => (await send("podcastPlay", e.key)) && toast("Playing") },
    art(e.cover, e.show || e.title, "thumb"),
    h("span", { class: "body" }, h("span", { class: "t", text: e.title }),
      h("span", { class: "s", text: [e.show, date, e.duration ? clock(e.duration) : null, e.played ? "played" : null].filter(Boolean).join(" · ") }),
      e.progress > 0 && !e.played ? meter(e.progress) : null),
    h("span", { class: "icon small-btn", role: "button", "aria-label": "More for " + e.title, onclick: ev => {
      ev.stopPropagation();
      sheet(e.title, [
        action("Add to queue", async () => (await send("podcastQueue", e.key)) && toast("Added to the queue")),
        action(e.played ? "Mark as not played" : "Mark as played", () => post("podcastPlayed", { value: e.key, played: !e.played }).then(() => render())),
      ]);
    } }, icon("more"))));
}

// ---------- now playing ----------
function openPlayer() { $("player").hidden = false; $("player").querySelector(".scroll").scrollTop = 0; document.body.style.overflow = "hidden"; loadQueue(true); still(); wake(); }
function closePlayer() { $("player").hidden = true; document.body.style.overflow = ""; wake(); }
$("mini").onclick = openPlayer;
$("closePlayer").onclick = closePlayer;
setIcon($("closePlayer"), "down");
setIcon($("prev"), "prev");
setIcon($("next"), "next");
setIcon($("shuffle"), "shuffle");
setIcon($("repeat"), "repeat");
setIcon($("back"), "back");

function toggle() {
  // On the phone the button follows the phone's own sound. iOS stops it
  // by itself (headphones connected or taken off, a call, Siri, a page it
  // reloaded) while the computer still plays: a tap then starts the sound
  // here again, from a fresh stream, instead of pausing the computer.
  if (!onPhone) send("toggle");
  else if (playingHere()) { userPaused = true; audio.pause(); send("pause"); }
  else {
    if (audio.paused) listen();
    if (!status.playing) send("resume");
  }
  showToggle();
}
function showToggle() {
  const on = playingHere();
  setIcon($("miniToggle"), on ? "pause" : "play");
  setIcon($("toggle"), on ? "pause" : "play");
  if ("mediaSession" in navigator) navigator.mediaSession.playbackState = on ? "playing" : "paused";
}
$("toggle").onclick = toggle;
$("miniToggle").onclick = e => { e.stopPropagation(); toggle(); };
$("next").onclick = () => send("next");
$("prev").onclick = () => send("previous");
$("shuffle").onclick = () => send("shuffle", !status.shuffle);
$("repeat").onclick = () => send("repeat", ({ off: 1, all: 2, one: 0 })[status.repeat] ?? 1);
$("vol").onchange = e => send("volume", Number(e.target.value));
$("seek").oninput = () => { seeking = true; $("pos").textContent = clock(Number($("seek").value)); };
$("seek").onchange = () => { seeking = false; if (!status.live) send("seek", Number($("seek").value)); };
$("clearQueue").onclick = () => sheet("Clear the queue?", [action("Clear the queue", () => post("clear").then(() => loadQueue(true)))]);
$("here").onclick = playHere;
$("there").onclick = playThere;

async function loadQueue(force) {
  if ($("player").hidden) return;
  const key = status.index + ":" + status.queue;
  if (!force && key === queueKey) return;
  queueKey = key;
  try {
    const d = await get("api/queue");
    const list = $("queue");
    if (!d.queue.length) { list.replaceChildren(h("li", { class: "empty", text: status.following ? "Following another app." : "The queue is empty." })); return; }
    list.replaceChildren(...d.queue.map(q => h("li", {},
      h("div", { class: "row" + (q.current ? " now" : "") },
        q.current ? V.meter() : null,
        h("button", { class: "body", onclick: () => send("play", q.index), "aria-current": q.current ? "true" : null },
          h("span", { class: "t", text: q.title }), h("span", { class: "s", text: [q.artist, clock(q.duration)].filter(Boolean).join(" · ") })),
        h("button", { class: "icon small-btn", "aria-label": "Move up", disabled: q.index === 0,
          onclick: () => post("move", { from: q.index, to: q.index - 1 }).then(() => loadQueue(true)) }, icon("up")),
        h("button", { class: "icon small-btn", "aria-label": "Move down", disabled: q.index === d.queue.length - 1,
          onclick: () => post("move", { from: q.index, to: q.index + 1 }).then(() => loadQueue(true)) }, icon("down")),
        h("button", { class: "icon small-btn", "aria-label": "Remove " + q.title,
          onclick: () => send("remove", q.index).then(() => loadQueue(true)) }, icon("close"))))));
  } catch (e) { /* the next refresh tries again */ }
}

// ---------- playing on the phone ----------
// CymtX's own mix as one endless MP3 stream; a fresh request each time
// starts at "now" instead of replaying what was buffered.
function listen() {
  userPaused = false;
  // A fresh name per stream: the visual asks where in it the phone is.
  streamName = Math.random().toString(36).slice(2, 10) + Date.now().toString(36);
  audio.src = "listen.mp3?n=" + streamName;
  audio.play().catch(() => toast("Tap play to start the sound here."));
}
function silence() { userPaused = true; clearTimeout(stuck); audio.pause(); audio.removeAttribute("src"); audio.load(); }
function playHere() { listen(); send("output", "phone"); }
function playThere() { silence(); send("output", "computer"); }
const again = () => {
  if (!onPhone || userPaused || !audio.getAttribute("src")) return;
  clearTimeout(retry);
  retry = setTimeout(listen, 2000);
};
audio.onerror = again;
audio.onended = again;
// iOS pauses the sound itself when the headphones change or a call comes
// in. The computer pauses with it, as music apps do, so the song waits for
// the next tap instead of playing on to no one.
audio.addEventListener("pause", () => setTimeout(() => {
  if (onPhone && audio.paused && !userPaused && audio.getAttribute("src") && status.playing) {
    userPaused = true;
    send("pause");
  }
  showToggle();
}, 0));
audio.addEventListener("playing", () => { clearTimeout(stuck); showToggle(); });
// A route change can also leave the stream stuck without a pause: after
// eight seconds of waiting, start a fresh one.
const waiting = () => {
  clearTimeout(stuck);
  stuck = setTimeout(() => { if (onPhone && !userPaused && !audio.paused) listen(); }, 8000);
};
audio.addEventListener("waiting", waiting);
audio.addEventListener("stalled", waiting);
audio.addEventListener("timeupdate", () => clearTimeout(stuck));
if ("mediaSession" in navigator) {
  const ms = navigator.mediaSession;
  ms.setActionHandler("play", () => { if (onPhone) listen(); send("resume"); });
  ms.setActionHandler("pause", () => { userPaused = true; audio.pause(); send("pause"); });
  ms.setActionHandler("nexttrack", () => send("next"));
  ms.setActionHandler("previoustrack", () => send("previous"));
}

// ---------- the visual and the pixel meters ----------
// What runs, and when: the visual only while Now Playing is open on it, the
// little meters only while the mini player or the queue shows, and either
// only with the page in view, the music playing and motion allowed. The
// spectrum comes from CymtX (api/visual) at 30 frames a second for the
// visual, 15 for the meters alone, and stops when nothing needs it.
const V = window.CymtxVisual;
let BG = "#0d0c10";
const CELL = 6;
const reduce = window.matchMedia("(prefers-reduced-motion: reduce)");
const pixels = new V.Pixels();
const feed = new V.Feed();
let screen = null, visualMode = localStorage.getItem("cymtx.visual") || "ring";
let coloursSeen = "", songSeen = null, raf = 0, lastFrame = 0, nameTimer = 0;
const eased = { pulse: 0, level: 0, low: 0, mid: 0, high: 0 };
if (visualMode !== "off" && !V.MODES.some(m => m.id === visualMode)) visualMode = "ring";
pixels.setMode(visualMode === "off" ? "ring" : visualMode);
$("miniMeter").append(V.meter());

function motion() { return !reduce.matches && !status.calm; }
function visualShown() { return !$("player").hidden && visualMode !== "off" && !document.hidden; }
function metersShown() { return !document.hidden && (!$("mini").hidden || !$("player").hidden); }
function playingHere() { return !!status.playing && (!onPhone || !audio.paused); }
function stageLabel() {
  const name = visualMode === "off" ? "Off" : V.MODES.find(m => m.id === visualMode).name;
  $("stage").setAttribute("aria-label", `Visual: ${name}. Tap to change.`);
}
function sizeVisual() {
  const stage = $("stage");
  const w = Math.ceil(stage.clientWidth / CELL), hh = Math.ceil(stage.clientHeight / CELL);
  if (!w || !hh) return;
  pixels.resize(w, hh);
  const canvas = $("visual");
  canvas.style.width = w * CELL + "px";
  canvas.style.height = hh * CELL + "px";
}
// One frame without moving on, so a held or paused visual isn't empty.
function still() {
  if (visualMode === "off" || $("player").hidden) return;
  if (!screen) screen = new V.Screen($("visual"));
  sizeVisual();
  $("cover").style.scale = "";
  pixels.step(0, { pulse: 0, level: 0.3, low: 0.3, mid: 0.3, high: 0.3 });
  screen.draw(pixels, CELL, Math.min(2, window.devicePixelRatio || 1), 0);
}
function setVisual(mode, announce) {
  visualMode = mode;
  localStorage.setItem("cymtx.visual", mode);
  $("stage").dataset.mode = mode;
  if (mode !== "off") pixels.setMode(mode);
  stageLabel();
  if (announce) {
    const label = $("visualName");
    V.scramble(label, (mode === "off" ? "Off" : V.MODES.find(m => m.id === mode).name).toUpperCase(), motion(), 300);
    label.classList.add("show");
    clearTimeout(nameTimer);
    nameTimer = setTimeout(() => label.classList.remove("show"), 1100);
  }
  still();
  wake();
}
$("stage").onclick = () => {
  const order = ["off", ...V.MODES.map(m => m.id)];
  setVisual(order[(order.indexOf(visualMode) + 1) % order.length], true);
};
$("stage").dataset.mode = visualMode;
stageLabel();
new ResizeObserver(() => still()).observe($("stage"));

// Opens, changes or closes the spectrum stream to match what is on screen.
function wantFeed() {
  if (!motion() || !playingHere()) return null;
  if (visualShown()) return { fps: 30, wave: visualMode === "phosphor" };
  if (metersShown()) return { fps: 15, wave: false };
  return null;
}
function wake() {
  const want = wantFeed();
  if (want) feed.open(want.fps, want.wave, onPhone ? streamName : "");
  else feed.close();
  if (want && !raf) { lastFrame = performance.now(); raf = requestAnimationFrame(frame); }
  if (!want) for (const m of document.getElementsByClassName("peq")) V.setMeter(m, [0.25, 0.5, 0.25]);
}
// Like the desktop's MotionClock: quick to rise, softer to fall.
const ease = (now, target, dt, rise, fall) => now + (target - now) * (1 - Math.exp(-dt * (target > now ? rise : fall)));
function frame(now) {
  raf = 0;
  const want = wantFeed();
  if (!want) { wake(); return; }
  const dt = Math.min((now - lastFrame) / 1000, 1 / 20);
  lastFrame = now;
  const m = feed.sample(onPhone ? audio.currentTime : null);
  if (m.fresh) {
    const avg = (a, b) => { let t = 0; for (let i = a; i < b; ++i) t += m.bands[i]; return t / (b - a); };
    eased.pulse = ease(eased.pulse, m.pulse, dt, 40, 9);
    eased.level = ease(eased.level, m.level, dt, 14, 5);
    eased.low = ease(eased.low, avg(0, 10), dt, 20, 6);
    eased.mid = ease(eased.mid, avg(10, 36), dt, 20, 6);
    eased.high = ease(eased.high, avg(36, 64), dt, 20, 6);
  }
  const levels = [eased.low, eased.mid, eased.high];
  for (const el of document.getElementsByClassName("peq")) V.setMeter(el, levels);
  if (visualShown()) {
    if (!screen) { screen = new V.Screen($("visual")); sizeVisual(); }
    pixels.bands.set(m.bands);
    pixels.wave = m.wave;
    pixels.step(dt, eased);
    screen.draw(pixels, CELL, Math.min(2, window.devicePixelRatio || 1), eased.pulse);
    if (visualMode === "ring") $("cover").style.scale = String(1 + eased.pulse * 0.015);
  }
  raf = requestAnimationFrame(frame);
}
reduce.addEventListener("change", () => { still(); wake(); });
audio.addEventListener("playing", wake);
audio.addEventListener("pause", wake);

// ---------- status ----------
// The computer's Omarchy theme, on the phone: colours from look.js, kept
// for the next open so the page starts in them instead of flashing.
let lookSeen = "";
function applyLook(theme) {
  const key = JSON.stringify(theme || {});
  if (key === lookSeen) return false;
  lookSeen = key;
  const look = window.CymtxLook.derive(theme);
  const rootStyle = document.documentElement.style;
  for (const [name, value] of Object.entries(look.vars)) rootStyle.setProperty(name, value);
  rootStyle.colorScheme = look.dark ? "dark" : "light";
  document.querySelector('meta[name="theme-color"]').content = look.vars["--bg"];
  document.querySelector('meta[name="color-scheme"]').content = look.dark ? "dark" : "light";
  BG = look.stage;
  coloursSeen = "";
  try { localStorage.setItem("cymtx.look", key); } catch (e) { /* private mode */ }
  return true;
}
try { applyLook(JSON.parse(localStorage.getItem("cymtx.look") || "null")); } catch (e) { applyLook(null); }
let themeSeen = null;
async function refresh() {
  let d;
  try { d = await get("api/status"); } catch (e) { return; }
  status = d.status || {};
  if (status.theme) {
    applyLook(status.theme);
    // The theme changed on the computer (or from here): the picker shows it.
    if (themeSeen !== null && themeSeen !== status.theme.name && tab === "settings" && stacks.settings.length === 1) render(true);
    themeSeen = status.theme.name;
  } else if (status.accent) applyLook({ accent: status.accent });
  const colours = [0, 1, 2, 3, 4, 5].map(i => (status.palette || [])[i] || status.accent || "#c792ea").join(" ");
  if (colours !== coloursSeen) { coloursSeen = colours; pixels.setColours(colours.split(" "), BG); still(); }
  onPhone = status.output === "phone";
  if (!onPhone && audio.getAttribute("src")) silence();
  const has = !!status.title;
  $("mini").hidden = !has;
  const song = (status.title || "") + "\n" + (status.artist || "") + "\n" + (status.album || "");
  if (song !== songSeen) {
    songSeen = song;
    // The title decrypts into place, as on the desktop.
    V.scramble($("miniTitle"), status.title || "", motion());
    V.scramble($("title"), status.title || "Nothing playing", motion());
    $("miniArtist").textContent = status.artist || "";
    $("artist").textContent = [status.artist, status.album].filter(Boolean).join(" · ");
  }
  showToggle();
  $("miniFill").style.width = status.duration > 0 ? Math.min(100, 100 * status.position / status.duration) + "%" : (status.live ? "100%" : "0");
  if (!seeking) {
    $("seek").max = String(Math.max(1, Math.floor(status.duration || 0)));
    $("seek").value = String(Math.floor(status.position || 0));
    $("pos").textContent = clock(status.position);
  }
  $("seek").disabled = !!status.live || !status.duration;
  $("len").textContent = status.live ? "LIVE" : clock(status.duration);
  $("shuffle").setAttribute("aria-pressed", String(!!status.shuffle));
  $("repeat").setAttribute("aria-pressed", String(status.repeat && status.repeat !== "off"));
  $("repeat").classList.toggle("one", status.repeat === "one");
  if (document.activeElement !== $("vol")) $("vol").value = status.volume || 0;
  $("here").className = onPhone ? "on" : "";
  $("there").className = onPhone ? "" : "on";
  $("whereTag").textContent = onPhone ? "Playing on this phone" : "Playing on the computer";
  $("whereNote").textContent = onPhone && status.following
    ? "Spotify and the apps CymtX follows play on the computer only."
    : onPhone && audio.paused ? "Tap play to hear it on this phone."
    : onPhone ? "About two seconds behind the buttons. The lock screen controls work too." : "";
  const key = (status.cover || "") + "|" + (status.title || "");
  if (key !== coverKey) {
    coverKey = key;
    const src = status.cover ? coverUrl(status.cover) : "";
    for (const img of [$("cover"), $("miniCover")]) {
      // No cover (most radio): CymtX's own mark instead of an empty frame.
      img.onerror = () => { if (!img.src.endsWith("icon-512.png")) img.src = "icon-512.png"; };
      img.src = src || "icon-512.png";
    }
    if ("mediaSession" in navigator && "MediaMetadata" in window) {
      navigator.mediaSession.metadata = new MediaMetadata({
        title: status.title || "CymtX", artist: status.artist || "", album: status.album || "",
        artwork: src ? [{ src: new URL(src, location.href).href, sizes: "512x512", type: "image/jpeg" }] : [],
      });
    }
  }
  loadQueue(false);
  wake();
}

document.addEventListener("keydown", e => { if (e.key === "Escape") { if (!$("actions").hidden) closeSheet(); else if (!$("player").hidden) closePlayer(); } });
document.addEventListener("visibilitychange", () => { if (!document.hidden) refresh(); wake(); });
buildTabs();
render();
refresh();
setInterval(() => { if (!document.hidden || onPhone) refresh(); }, 1000);
