"use strict";
// CymtX's pixel visualisers on the phone: Ring, Skyline, Phosphor, Pulsar,
// Waterfall, Warp, Aurora, Ember, Pond, Lava and Colony, ported line for line from the desktop's
// PixelVisual (src/visualizers.cpp), so both draw the same thing.
//
// Built for a phone's battery:
// - The phone does no audio analysis. CymtX already measures the music on
//   the computer; it sends the 64 bands, the beat and the loudness (a few
//   kilobytes a second) down api/visual. Analysing on the phone would mean
//   routing the sound through Web Audio, which iOS stops with the screen
//   locked.
// - Each visual is drawn one pixel per 6-point cell, about 4,000 pixels a
//   frame, into a small texture; the GPU enlarges it into LEDs with gaps and
//   a bloom (the desktop's ledgrid shader, in WebGL 2), or a plain canvas
//   does the enlarging where WebGL 2 is missing.
// - Nothing runs unless the visual is on screen and the music is playing.
window.CymtxVisual = (() => {
  const TAU = Math.PI * 2;
  const BANDS = 64;
  const BAYER = [[0, 8, 2, 10], [12, 4, 14, 6], [3, 11, 1, 9], [15, 7, 13, 5]].map(r => r.map(v => v / 16));
  const clamp = (v, a, b) => (v < a ? a : v > b ? b : v);
  // Pixels are packed as little-endian RGBA, the order a texture upload wants.
  const pack = (r, g, b) => ((255 << 24) | (b << 16) | (g << 8) | r) >>> 0;
  const parse = hex => {
    const m = /^#?([0-9a-f]{6})/i.exec(hex || "");
    if (!m) return null;
    const n = parseInt(m[1], 16);
    return pack(n >> 16, (n >> 8) & 255, n & 255);
  };
  const mix = (a, b, t) => {
    const w = Math.round(clamp(t, 0, 1) * 256), iw = 256 - w;
    return pack(((a & 255) * iw + (b & 255) * w + 128) >> 8,
      (((a >>> 8) & 255) * iw + ((b >>> 8) & 255) * w + 128) >> 8,
      (((a >>> 16) & 255) * iw + ((b >>> 16) & 255) * w + 128) >> 8);
  };
  const gray = c => (((c & 255) * 11 + ((c >>> 8) & 255) * 16 + ((c >>> 16) & 255) * 5) / 32) | 0;
  const RAMP_STEPS = 9;

  const MODES = [
    { id: "ring", name: "Ring" }, { id: "skyline", name: "Skyline" }, { id: "phosphor", name: "Phosphor" },
    { id: "pulsar", name: "Pulsar" }, { id: "waterfall", name: "Waterfall" }, { id: "warp", name: "Warp" },
    { id: "aurora", name: "Aurora" }, { id: "ember", name: "Ember" }, { id: "pond", name: "Pond" },
    { id: "lava", name: "Lava" }, { id: "colony", name: "Colony" },
  ];

  class Pixels {
    constructor() {
      this.mode = "ring";
      this.w = 0; this.h = 0;
      this.data = new Uint32Array(0);
      this.glow = new Float32Array(0);
      this.hue = new Float32Array(0);
      this.cells = new Uint8Array(0); this.cellsNext = new Uint8Array(0); this.age = new Uint8Array(0);
      this.cooldown = 0;
      this.history = []; this.stars = [];
      this.caps = new Float32Array(BANDS); this.capFall = new Float32Array(BANDS);
      this.time = 0; this.scroll = 0; this.flash = 0; this.floor = 0; this.rotation = 0;
      this.middle = 0.5;
      this.seed = 0x2545F491;
      this.bands = new Float32Array(BANDS);
      this.wave = null;
      this.window = parse("#0d0c10");
      this.palette = new Array(6).fill(parse("#ffd60a"));
      this.lut = new Uint32Array(RAMP_STEPS + 1);
      this.rebuildRamp();
    }
    setMode(mode) {
      if (mode === this.mode) return;
      this.mode = mode;
      this.glow.fill(0); this.hue.fill(0); this.cells.fill(0); this.age.fill(0);
      this.history = []; this.stars = []; this.scroll = 0; this.cooldown = 0;
    }
    // accent, cyan, blue, magenta, bright, foreground: the theme's colours.
    setColours(list, window) {
      const fallback = parse(list[0]) || parse("#ffd60a");
      this.palette = [0, 1, 2, 3, 4, 5].map(i => parse(list[i]) || fallback);
      this.window = parse(window) || this.window;
      this.rebuildRamp();
    }
    resize(w, h) {
      w = Math.max(1, w | 0); h = Math.max(1, h | 0);
      if (w === this.w && h === this.h) return false;
      this.w = w; this.h = h;
      this.data = new Uint32Array(w * h);
      this.glow = new Float32Array(w * h);
      this.hue = new Float32Array(w * h);
      this.cells = new Uint8Array(w * h); this.cellsNext = new Uint8Array(w * h); this.age = new Uint8Array(w * h);
      this.history = []; this.stars = [];
      return true;
    }
    random01() {
      let s = this.seed;
      s ^= s << 13; s >>>= 0; s ^= s >>> 17; s ^= s << 5; s >>>= 0;
      this.seed = s;
      return (s & 0xFFFFFF) / 0x1000000;
    }
    band(u) {
      const at = clamp(u, 0, 1) * (BANDS - 1), i = at | 0, f = at - i;
      const b = this.bands[i] * (1 - f) + this.bands[Math.min(i + 1, BANDS - 1)] * f;
      return this.floor >= 0.99 ? 0 : clamp((b - this.floor) / (1 - this.floor), 0, 1);
    }
    rebuildRamp() {
      const p = this.palette, win = this.window;
      const stops = [win, p[2], p[3], p[0], mix(p[0], p[5], 0.65)];
      for (let k = 0; k <= RAMP_STEPS; ++k) {
        const s = (k / RAMP_STEPS) * 4, i = Math.min(3, s | 0), f = s - i;
        let a = stops[i], b = stops[i + 1];
        if (i === 0) b = mix(win, stops[1], 0.55);
        if (i === 1) a = mix(win, stops[1], 0.55);
        this.lut[k] = mix(a, b, f);
      }
    }
    ramp(t, x, y) {
      const q = clamp(t, 0, 1) * RAMP_STEPS + BAYER[y & 3][x & 3] - 0.5;
      return this.lut[clamp(Math.floor(q + 0.5), 0, RAMP_STEPS)];
    }
    tint(base, v, x, y) {
      const q = clamp(v, 0, 1) * 5 + BAYER[y & 3][x & 3] - 0.5;
      return mix(this.window, base, clamp(Math.floor(q + 0.5) / 5, 0, 1));
    }
    plot(x, y, c) {
      if (x < 0 || y < 0 || x >= this.w || y >= this.h) return;
      this.data[y * this.w + x] = c;
    }
    fade(keep) { const g = this.glow; for (let i = 0; i < g.length; ++i) g[i] *= keep; }

    // dt seconds; m = the eased beat, loudness, bass, mids, treble (0..1).
    step(dt, m) {
      if (!this.w) return;
      this.time += dt;
      this.flash = Math.max(this.flash * Math.exp(-dt / 0.12), m.pulse > 0.5 ? 1 : 0);
      if (dt > 0) {
        let mean = 0;
        for (let i = 0; i < BANDS; ++i) mean += this.bands[i];
        mean /= BANDS;
        this.floor += (clamp(mean, 0, 1) * 0.6 - this.floor) * (1 - Math.exp(-dt / 0.8));
      }
      const fn = this[this.mode];
      if (fn) fn.call(this, dt, m);
    }

    skyline(dt, m) {
      const w = this.w, h = this.h, p = this.palette;
      this.data.fill(0);
      const horizon = Math.trunc(h * 0.68), centre = w * this.middle;
      const half = Math.max(1, Math.min(centre, w - centre)), maxH = horizon - h * 0.08;
      for (let x = 0; x < w; ++x) {
        const reach = Math.abs(x - centre + 0.5) / half, u = Math.min(1, reach);
        const bi = clamp(Math.trunc(u * (BANDS - 1)), 0, BANDS - 1);
        const v = Math.pow(this.band(u), 1.35) * clamp(1 - (reach - 1) * 2.5, 0, 1);
        const top = horizon - Math.round(v * maxH);
        if (v >= this.caps[bi]) { this.caps[bi] = v; this.capFall[bi] = 0; }
        else {
          this.capFall[bi] += dt * 0.9;
          this.caps[bi] = Math.max(v, this.caps[bi] - this.capFall[bi] * dt * 6);
        }
        for (let y = top; y < horizon; ++y) {
          const height = (horizon - y) / maxH, tip = y === top && v > 0.12 ? 0.22 : 0;
          this.plot(x, y, this.ramp(0.22 + 0.56 * height + tip + 0.10 * this.flash, x, y));
        }
        const cap = this.caps[bi], capY = horizon - 2 - Math.round(cap * maxH);
        if (capY >= 0 && cap > 0.02) this.plot(x, capY, mix(p[0], p[5], 0.35 * this.flash));
        const depth = Math.trunc((horizon - top) * 0.45);
        for (let d = 1; d < depth && horizon + d < h; ++d) {
          const fadeOut = 1 - d / Math.max(1, depth);
          const wobble = Math.round(Math.sin(d * 0.9 + this.time * 6) * m.pulse * 1.5);
          const sx = clamp(x + wobble, 0, w - 1);
          if ((d + Math.trunc(this.time * 20)) % 3 === 0) continue;
          this.plot(sx, horizon + d, this.tint(p[2], 0.55 * fadeOut * (0.4 + v), sx, horizon + d));
        }
      }
      for (let x = 0; x < w; ++x) this.plot(x, horizon, this.tint(p[1], 0.35 + 0.5 * this.flash, x, horizon));
    }

    // The phone gets the trace already triggered and averaged (128 columns).
    phosphor(dt, m) {
      const w = this.w, h = this.h, p = this.palette, glow = this.glow, hue = this.hue;
      this.fade(Math.exp(-dt / 0.07));
      const wave = this.wave;
      if (wave && wave.length) {
        let peak = 0.02;
        for (let i = 0; i < wave.length; ++i) peak = Math.max(peak, Math.abs(wave[i]));
        this.scroll += (peak - this.scroll) * (peak > this.scroll ? 0.5 : 0.06);
        const gain = (0.40 * h) / Math.max(0.03, this.scroll);
        let px = -1, py = 0;
        for (let x = 0; x < w; ++x) {
          const a = Math.floor((x / w) * wave.length), b = Math.max(a + 1, Math.floor(((x + 1) / w) * wave.length));
          let s = 0;
          for (let i = a; i < b && i < wave.length; ++i) s += wave[i];
          s /= Math.max(1, Math.min(b, wave.length) - a);
          const y = clamp(Math.round(h * 0.5 - s * gain), 0, h - 1);
          if (px >= 0) {
            for (let yy = Math.min(py, y); yy <= Math.max(py, y); ++yy) {
              const i = yy * w + x;
              glow[i] = Math.min(1, glow[i] + 0.9);
              hue[i] = this.flash;
            }
          }
          px = x; py = y;
        }
      }
      const gx = Math.max(8, Math.trunc(w / 6)), gy = Math.max(8, Math.trunc(h / 4)), mid = h >> 1;
      for (let y = 0; y < h; ++y)
        for (let x = 0; x < w; ++x) {
          const i = y * w + x;
          let g = glow[i];
          if (x > 0 && x + 1 < w && y > 0 && y + 1 < h)
            g = Math.max(g, 0.35 * Math.max(glow[i - 1], glow[i + 1], glow[i - w], glow[i + w]));
          if (g < 0.04) {
            const grid = (x % gx === 0 || y % gy === 0 || y === mid) && (x + y) % 2 === 0;
            this.data[i] = grid ? this.tint(p[1], y === mid ? 0.22 : 0.12, x, y) : 0;
            continue;
          }
          const trace = mix(p[1], p[0], hue[i]);
          const hot = mix(trace, p[5], Math.max(0, g - 0.75) * 2.4);
          this.data[i] = this.tint(hot, Math.min(1, g * 1.15), x, y);
        }
    }

    pulsar(dt) {
      const w = this.w, h = this.h, p = this.palette, mid = this.middle;
      this.scroll += dt;
      if (!this.history.length || this.scroll > 0.07) {
        this.scroll = 0;
        const row = new Float32Array(w);
        for (let x = 0; x < w; ++x) {
          const u = Math.abs((x + 0.5) / w - mid) / Math.min(mid, 1 - mid);
          const bell = Math.exp(-Math.pow(u * 2.4, 2));
          row[x] = (Math.pow(this.band(u * 0.8), 1.6) * 1.3 + 0.05 * this.random01()) * bell;
        }
        this.history.push(row);
        const lines = clamp(Math.trunc(h / 5), 12, 26);
        while (this.history.length > lines) this.history.shift();
      }
      this.data.fill(0);
      const n = this.history.length;
      if (!n) return;
      const spacing = (h * 0.70) / Math.max(n, 12), amp = spacing * 7;
      const halfSpan = Math.min(mid, 1 - mid) * 0.86 * w;
      const left = Math.max(0, Math.trunc(w * mid - halfSpan)), right = Math.min(w, Math.trunc(w * mid + halfSpan));
      const floor = new Int32Array(w).fill(h);
      const back = mix(p[0], p[5], 0.5);
      for (let k = 0; k < n; ++k) {
        const row = this.history[n - 1 - k];
        const base = Math.trunc(h * 0.92 - k * spacing), depth = 1 - k / n, newest = k === 0;
        let before = -1;
        for (let x = left; x < right; ++x) {
          const lifted = row[x] * amp, y = base - Math.round(lifted);
          const rise = clamp(lifted / (spacing * 2.2), 0, 1);
          const c = newest ? mix(p[5], p[0], 0.4 + 0.6 * this.flash) : mix(p[2], back, rise * depth);
          const bright = (0.16 + 0.84 * rise) * (0.3 + 0.7 * depth) + (newest ? 0.25 : 0);
          const from = before < 0 ? y : Math.min(y, before + (y > before ? 1 : 0));
          const to = before < 0 ? y : Math.max(y, before - (y < before ? 1 : 0));
          for (let yy = from; yy <= to; ++yy)
            if (yy < floor[x]) this.plot(x, yy, this.tint(c, Math.min(1, bright), x, yy));
          before = y;
          floor[x] = Math.min(floor[x], from);
        }
      }
    }

    waterfall(dt) {
      const w = this.w, h = this.h, glow = this.glow, hue = this.hue;
      this.scroll += dt * 34;
      let rows = Math.trunc(this.scroll);
      this.scroll -= rows;
      rows = Math.min(rows, h);
      if (dt === 0) rows = 1;
      if (rows > 0 && rows < h) {
        glow.copyWithin(rows * w, 0, (h - rows) * w);
        hue.copyWithin(rows * w, 0, (h - rows) * w);
      }
      for (let r = 0; r < rows; ++r)
        for (let x = 0; x < w; ++x) {
          glow[r * w + x] = Math.pow(this.band((x + 0.5) / w), 2.4) * 0.9;
          hue[r * w + x] = this.flash > 0.8 ? 1 : 0;
        }
      const accent = this.palette[0];
      for (let y = 0; y < h; ++y)
        for (let x = 0; x < w; ++x) {
          const i = y * w + x;
          if (x === 0 && hue[i] > 0.5) { this.data[i] = accent; continue; }
          const v = glow[i] * (1 - 0.75 * (y / h));
          this.data[i] = v < 0.08 ? 0 : this.ramp(v, x, y);
        }
    }

    warp(dt, m) {
      const w = this.w, h = this.h, p = this.palette, glow = this.glow, hue = this.hue;
      if (!this.stars.length)
        for (let i = 0; i < 260; ++i)
          this.stars.push({ x: this.random01() * 2 - 1, y: this.random01() * 2 - 1, z: this.random01() * 0.95 + 0.05, px: -1, py: -1 });
      this.fade(Math.exp(-dt / 0.09));
      const speed = 0.18 + 1.1 * m.level + 1.8 * m.pulse;
      const cx = w * this.middle, cy = h * 0.5, scale = Math.min(w, h) * 0.5;
      for (const s of this.stars) {
        s.z -= speed * dt;
        if (s.z <= 0.02) {
          Object.assign(s, { x: this.random01() * 2 - 1, y: this.random01() * 2 - 1, z: 1, px: -1, py: -1 });
          continue;
        }
        const sx = cx + (s.x / s.z) * scale * 0.35, sy = cy + (s.y / s.z) * scale * 0.35;
        if (sx < 0 || sy < 0 || sx >= w || sy >= h) { s.z = 0; continue; }
        const hh = ((Math.atan2(s.y, s.x) / TAU) + 1) % 1;
        const steps = s.px < 0 ? 1 : Math.max(1, Math.trunc(Math.hypot(sx - s.px, sy - s.py)));
        for (let k = 0; k <= steps; ++k) {
          const t = k / steps;
          const x = Math.trunc(s.px < 0 ? sx : s.px + (sx - s.px) * t);
          const y = Math.trunc(s.py < 0 ? sy : s.py + (sy - s.py) * t);
          if (x < 0 || y < 0 || x >= w || y >= h) continue;
          const i = y * w + x;
          glow[i] = Math.min(1, glow[i] + 0.25 + 0.75 * (1 - s.z));
          hue[i] = hh;
        }
        s.px = sx; s.py = sy;
      }
      this.data.fill(0);
      const r0 = scale * (0.16 + 0.05 * m.pulse);
      for (let a = 0; a < 180; ++a) {
        const t = a / 180, u = Math.abs(t * 2 - 1);
        const r = r0 + this.band(u) * scale * 0.22, ang = t * TAU + this.time * 0.15;
        const c = Math.cos(ang), sn = Math.sin(ang);
        for (let rr = r0; rr <= r; rr += 1) {
          const x = Math.trunc(cx + c * rr), y = Math.trunc(cy + sn * rr);
          this.plot(x, y, this.ramp(0.35 + (0.65 * (rr - r0)) / Math.max(1, r - r0 + 1), x, y));
        }
      }
      for (let i = 0; i < glow.length; ++i) {
        if (glow[i] < 0.06) continue;
        const x = i % w, y = (i / w) | 0;
        const base = hue[i] < 0.33 ? p[1] : hue[i] < 0.66 ? p[3] : p[0];
        this.data[i] = this.tint(mix(base, p[5], Math.max(0, glow[i] - 0.7) * 2), glow[i], x, y);
      }
    }

    aurora(dt, m) {
      const w = this.w, h = this.h, p = this.palette, data = this.data, t0 = this.time;
      data.fill(0);
      for (let y = 0; y < Math.trunc(h * 0.75); ++y)
        for (let x = 0; x < w; ++x) {
          const hsh = (Math.imul(x, 73856093) ^ Math.imul(y, 19349663)) >>> 0;
          if (hsh % 97 !== 0) continue;
          const tw = 0.5 + 0.5 * Math.sin(t0 * (1.5 + (hsh % 7) * 0.3) + hsh);
          this.plot(x, y, this.tint(p[5], 0.25 + 0.4 * tw, x, y));
        }
      const colours = [p[1], p[0], p[3]];
      for (let layer = 0; layer < 3; ++layer) {
        const speed = 0.06 + 0.04 * layer, base = h * (0.62 + 0.07 * layer);
        for (let x = 0; x < w; ++x) {
          const drift = x / w + t0 * speed;
          const fold = Math.sin(drift * TAU * (1.3 + 0.4 * layer)) * 0.5 + 0.5;
          const wave = Math.sin(drift * TAU * 3.1 + t0 * 0.7 + layer) * 0.5 + 0.5;
          const energy = this.band((drift * 0.7 + layer * 0.21) % 1);
          const reach = (0.18 + 0.55 * energy * (0.6 + 0.4 * fold)) * h;
          const bottom = base + Math.sin(drift * TAU * 2 + t0) * h * 0.03;
          const rays = 0.55 + 0.45 * Math.sin(x * 1.7 + layer * 2 + Math.sin(t0 * 0.9 + x * 0.21) * 2);
          const column = (0.35 + 0.65 * wave) * (0.5 + 0.5 * m.level) * rays;
          const span = Math.max(1, reach), top = Math.max(0, Math.trunc(bottom - reach));
          let falloff = Math.exp((-2.2 * (bottom - top)) / span);
          const stepUp = Math.exp(2.2 / span);
          for (let y = top; y <= Math.trunc(bottom); ++y, falloff *= stepUp) {
            if (y >= h) break;
            const t = (bottom - y) / span;
            let v = falloff * column;
            v += (t < 0.08 ? 0.45 : 0) * (0.4 + 0.6 * this.flash);
            if (v < 0.1) continue;
            const hem = mix(colours[layer], p[5], t < 0.08 ? 0.4 * this.flash : 0);
            const now = data[y * w + x], c = this.tint(hem, Math.min(1, v), x, y);
            data[y * w + x] = now >>> 24 && gray(now) > gray(c) ? now : c;
          }
        }
      }
      const ground = Math.trunc(h * 0.86), win = this.window;
      for (let y = ground; y < h; ++y)
        for (let x = 0; x < w; ++x) {
          const mirror = ground - (y - ground) * 2;
          const above = mirror >= 0 ? data[mirror * w + x] : 0;
          data[y * w + x] = above >>> 24 && (x + y) % 2 ? mix(win, above, 0.3) : win;
        }
    }

    // How many fixed-rate simulation steps this frame owes (see substeps()
    // in visualizers.cpp): the same speed at any frame rate.
    substeps(dt, rate, most) {
      if (dt <= 0) return 1;
      this.scroll += dt * rate;
      const n = Math.trunc(this.scroll);
      this.scroll -= n;
      return Math.min(n, most);
    }
    loudestBand() {
      let top = 0;
      for (let i = 1; i < BANDS; ++i) if (this.bands[i] > this.bands[top]) top = i;
      return top / (BANDS - 1);
    }

    // Ember: a fire fed from below by the spectrum, the bass in the middle.
    // The bed is speckled with hot spots (more where the music is loud);
    // each cell rises from the average of the cells under it, cooling, so
    // the hot spots grow into flames that lick, merge and break up.
    ember(dt, m) {
      const w = this.w, h = this.h, g = this.glow;
      const centre = w * this.middle, half = Math.max(1, Math.min(centre, w - centre));
      const steps = this.substeps(dt, 60, 4), cool = (1.6 - 0.9 * m.level) / h;
      for (let s = 0; s < steps; ++s) {
        for (let y = 0; y < h - 1; ++y) {
          const row = y * w, below = row + w, below2 = Math.min(y + 2, h - 1) * w;
          for (let x = 0; x < w; ++x) {
            const l = x > 0 ? x - 1 : x, r = x < w - 1 ? x + 1 : x;
            const avg = (g[below + l] + g[below + x] + g[below + r] + g[below2 + x]) * 0.25;
            g[row + x] = Math.max(0, avg * 0.995 - cool * this.random01() * 2);
          }
        }
        const feed = (h - 1) * w;
        for (let x = 0; x < w; ++x) {
          const reach = Math.abs(x - centre + 0.5) / half;
          const v = Math.pow(this.band(Math.min(1, reach)), 1.2) * clamp(1 - (reach - 1) * 2.5, 0, 1);
          const hot = this.random01() < 0.3 + 0.55 * v + 0.3 * this.flash;
          g[feed + x] = hot ? Math.min(1, 0.85 + 0.6 * v + 0.4 * this.flash) : 0.05;
        }
      }
      for (let y = 0; y < h; ++y)
        for (let x = 0; x < w; ++x) {
          const v = g[Math.min(y, h - 2) * w + x];
          this.data[y * w + x] = v < 0.15 ? 0 : this.ramp((v - 0.08) * 1.3, x, y);
        }
    }

    // Pond: drops on the beat where the music is loudest, a light rain from
    // the highs, and waves by the wave equation over two height fields.
    pondDrop(x, y, radius, strength) {
      const w = this.w, h = this.h, r = Math.trunc(radius);
      for (let dy = -r; dy <= r; ++dy)
        for (let dx = -r; dx <= r; ++dx) {
          const px = Math.trunc(x) + dx, py = Math.trunc(y) + dy, d = Math.hypot(dx, dy) / Math.max(1, radius);
          if (px < 1 || py < 1 || px >= w - 1 || py >= h - 1 || d > 1) continue;
          this.glow[py * w + px] -= strength * (1 - d * d);
        }
    }
    pond(dt, m) {
      const w = this.w, h = this.h;
      if (w < 3 || h < 3) return;
      this.cooldown -= dt;
      if (m.pulse > 0.5 && this.cooldown <= 0) {
        const u = this.loudestBand(), side = this.random01() < 0.5 ? -1 : 1;
        const x = clamp(w * this.middle + side * u * w * 0.45 + (this.random01() - 0.5) * w * 0.15, 2, w - 3);
        this.pondDrop(x, 2 + this.random01() * (h - 4), 1.5 + 2 * m.low, 1.2 + 1.2 * m.low);
        this.cooldown = 0.16;
      }
      if (this.random01() < dt * (1 + 6 * m.high))
        this.pondDrop(1 + this.random01() * (w - 2), 1 + this.random01() * (h - 2), 1, 0.35 + 0.4 * m.high);
      const steps = this.substeps(dt, 50, 4);
      for (let s = 0; s < steps; ++s) {
        const now = this.glow, last = this.hue;
        for (let y = 1; y < h - 1; ++y)
          for (let x = 1; x < w - 1; ++x) {
            const i = y * w + x;
            last[i] = ((now[i - 1] + now[i + 1] + now[i - w] + now[i + w]) * 0.5 - last[i]) * 0.975;
          }
        this.glow = last; this.hue = now;
      }
      const z = this.glow;
      this.data.fill(0);
      for (let y = 1; y < h - 1; ++y)
        for (let x = 1; x < w - 1; ++x) {
          const i = y * w + x;
          const v = ((z[i + 1] - z[i - 1]) + (z[i + w] - z[i - w])) * 1.6 + Math.abs(z[i]) * 0.5;
          if (v >= 0.08) this.data[i] = this.ramp(0.18 + 0.82 * Math.min(1, v) + 0.08 * this.flash, x, y);
        }
    }

    // Lava: seven soft blobs, each a part of the spectrum, that meet and part.
    lava(dt, m) {
      const w = this.w, h = this.h, p = this.palette, BLOBS = 7;
      while (this.stars.length < BLOBS)
        this.stars.push({ x: this.random01() * TAU, y: this.random01() * TAU, z: 0.6 + this.random01() * 0.8 });
      this.rotation += dt * (0.35 + 0.6 * m.level);
      const unit = Math.min(w, h), hues = [p[2], p[3], p[0], p[1]];
      const bx = new Float64Array(BLOBS), by = new Float64Array(BLOBS), br2 = new Float64Array(BLOBS);
      for (let i = 0; i < BLOBS; ++i) {
        const s = this.stars[i], u = (i + 0.5) / BLOBS;
        const t = this.rotation * s.z * (1.3 - 0.6 * (1 - u)), home = 0.72 - 0.44 * u;
        bx[i] = w * this.middle + Math.sin(t * 0.7 + s.x) * w * 0.34;
        by[i] = h * (home + 0.22 * Math.sin(t + s.y));
        const r = unit * ((0.13 - 0.05 * u) + 0.10 * this.band(u) + (u < 0.3 ? 0.03 * m.pulse : 0));
        br2[i] = r * r;
      }
      for (let y = 0; y < h; ++y)
        for (let x = 0; x < w; ++x) {
          let field = 0, best = 0, owner = 0;
          for (let i = 0; i < BLOBS; ++i) {
            const dx = x + 0.5 - bx[i], dy = y + 0.5 - by[i], f = br2[i] / (dx * dx + dy * dy + 1);
            field += f;
            if (f > best) { best = f; owner = i; }
          }
          if (field < 0.72) { this.data[y * w + x] = 0; continue; }
          const v = field < 1 ? 0.3 : Math.min(1, 0.55 + (field - 1) * 0.35 + 0.1 * this.flash);
          const base = mix(hues[owner % 4], p[5], field > 2.6 ? 0.45 : 0);
          this.data[y * w + x] = this.tint(base, v, x, y);
        }
    }

    // Colony: Conway's Life, seeded by the beat where the music is loudest.
    colonyStamp(x, y, pattern) {
      const SHAPES = [
        [[1, 0], [2, 1], [0, 2], [1, 2], [2, 2]],
        [[1, 0], [2, 0], [0, 1], [1, 1], [1, 2]],
        [[1, 0], [3, 1], [0, 2], [1, 2], [4, 2], [5, 2], [6, 2]],
      ];
      const w = this.w, h = this.h, flip = this.random01() < 0.5;
      for (const [dx, dy] of SHAPES[pattern % 3]) {
        const px = (((x + (flip ? -dx : dx)) % w) + w) % w, py = (((y + dy) % h) + h) % h;
        this.cells[py * w + px] = 1;
      }
    }
    colony(dt, m) {
      const w = this.w, h = this.h, n = w * h;
      if (w < 8 || h < 8) return;
      let cells = this.cells;
      this.cooldown -= dt;
      let alive = 0;
      for (let i = 0; i < n; ++i) alive += cells[i];
      if (alive < n / 60)
        for (let k = 0; k < 6; ++k)
          this.colonyStamp(Math.trunc(this.random01() * w), Math.trunc(this.random01() * h), Math.trunc(this.random01() * 3));
      if (m.pulse > 0.5 && this.cooldown <= 0) {
        const u = this.loudestBand(), side = this.random01() < 0.5 ? -1 : 1;
        this.colonyStamp(Math.trunc(w * this.middle + side * u * w * 0.45), Math.trunc(this.random01() * h), Math.trunc(this.random01() * 3));
        this.cooldown = 0.2;
      }
      for (let k = Math.trunc(m.high * 4 * this.random01()); k > 0; --k) cells[Math.trunc(this.random01() * (n - 1))] = 1;
      this.rotation += dt * (6 + 10 * m.level);
      const gens = dt <= 0 ? 0 : Math.min(3, Math.trunc(this.rotation));
      if (dt > 0) this.rotation -= Math.trunc(this.rotation);
      this.fade(Math.exp(-dt / 0.45));
      for (let g = 0; g < gens; ++g) {
        const a = this.cells, next = this.cellsNext;
        for (let y = 0; y < h; ++y) {
          const up = ((y + h - 1) % h) * w, row = y * w, down = ((y + 1) % h) * w;
          for (let x = 0; x < w; ++x) {
            const l = (x + w - 1) % w, r = (x + 1) % w;
            const count = a[up + l] + a[up + x] + a[up + r] + a[row + l] + a[row + r] + a[down + l] + a[down + x] + a[down + r];
            const i = row + x, live = count === 3 || (count === 2 && a[i]) ? 1 : 0;
            next[i] = live;
            if (a[i] && !live) this.glow[i] = 1;
            this.age[i] = live ? Math.min(255, this.age[i] + 1) : 0;
          }
        }
        this.cells = next; this.cellsNext = a;
      }
      cells = this.cells;
      const p = this.palette;
      for (let y = 0; y < h; ++y)
        for (let x = 0; x < w; ++x) {
          const i = y * w + x;
          if (cells[i]) this.data[i] = this.ramp(0.5 + 0.45 * Math.exp(-this.age[i] / 14) + 0.1 * this.flash, x, y);
          else if (this.glow[i] > 0.12) this.data[i] = this.tint(p[2], this.glow[i] * 0.55, x, y);
          else this.data[i] = 0;
        }
    }

    ring(dt, m) {
      const w = this.w, h = this.h, p = this.palette, data = this.data;
      data.fill(0);
      const cx = w / 2, cy = h / 2, outer = Math.min(w, h) / 2, inner = outer * 0.56, span = outer - inner;
      const rays = BANDS * 2, calm = dt === 0;
      if (!calm) this.rotation += (0.0006 + m.level * 0.004) * dt * 60;
      const r0 = inner + 1 + m.pulse * span * 0.05;
      const tearing = m.pulse > 0.72, tearSeed = Math.trunc(this.rotation * 100000) >>> 0;
      const accent = p[0], win = this.window;
      const glowCore = clamp(0.08 + m.level * 0.35 + m.pulse * 0.2, 0, 0.55);
      for (let y = 0; y < h; ++y) {
        let shift = 0;
        if (tearing) {
          const hsh = (Math.imul(y + 1000, 2654435761 | 0) ^ tearSeed) >>> 0;
          if (hsh % 9 === 0) shift = hsh & 16 ? 1 : -1;
        }
        for (let x = 0; x < w; ++x) {
          const dx = x + 0.5 - cx - shift, dy = y + 0.5 - cy, r = Math.sqrt(dx * dx + dy * dy);
          if (r > outer || r < inner * 0.9) continue;
          let angle = Math.atan2(dy, dx) + Math.PI / 2 - this.rotation;
          angle = (angle + 4 * Math.PI) % TAU;
          const i = clamp(Math.trunc((angle / TAU) * rays), 0, rays - 1);
          const b = i < BANDS ? i : rays - 1 - i;
          const v = calm ? 0.15 : this.band(b / (BANDS - 1));
          const reach = r0 + 1 + v * (span - 2) * (0.75 + m.pulse * 0.25);
          if (r >= r0 && r <= reach) {
            const along = (r - r0) / Math.max(1, reach - r0);
            data[y * w + x] = r > reach - 1.2 && v > 0.3
              ? mix(accent, p[5], 0.35 + 0.5 * v)
              : this.tint(mix(accent, p[1], along * 0.8), clamp(0.95 - along * 0.6 + m.pulse * 0.15, 0, 1), x, y);
          } else {
            const g = glowCore * (1 - clamp((r - inner * 0.9) / (outer - inner * 0.9), 0, 1));
            if (g > 0.03) data[y * w + x] = mix(win, accent, g);
          }
        }
      }
    }
  }

  // ---------- the LED wall ----------
  const VERTEX = `#version 300 es
out vec2 uv;
void main() {
  vec2 p = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2));
  uv = p;
  gl_Position = vec4(p.x * 2.0 - 1.0, 1.0 - p.y * 2.0, 0.0, 1.0);
}`;
  // src/shaders/ledgrid.frag, in GLSL ES.
  const FRAGMENT = `#version 300 es
precision highp float;
in vec2 uv;
out vec4 fragColor;
uniform sampler2D source;
uniform vec2 cells;
uniform float cell;
uniform float device;
uniform float pulse;
uniform float glow;
void main() {
  vec2 at = uv * cells;
  vec2 id = floor(at);
  vec2 f = fract(at);
  float gap = 1.0 / cell;
  float inside = step(gap, f.x) * step(gap, f.y);
  vec4 c = texture(source, (id + 0.5) / cells, -8.0);
  vec2 o = (f - 0.5 - gap * 0.5) * 2.0;
  float r2 = dot(o, o);
  float lum = max(c.r, max(c.g, c.b));
  float profile = 1.08 - 0.22 * r2;
  float hot = smoothstep(0.6, 1.0, lum) * exp(-r2 * 2.5) * 0.45;
  vec4 led = vec4(c.rgb * profile + vec3(hot) * c.a, c.a);
  led *= 1.0 + 0.22 * pulse;
  float base = log2(max(device, 1.0));
  vec3 bloom = texture(source, uv, base + 1.0).rgb * 0.45
             + texture(source, uv, base + 2.0).rgb * 0.35
             + texture(source, uv, base + 3.0).rgb * 0.3;
  bloom *= glow * (0.8 + 0.7 * pulse);
  vec4 col = led * inside;
  col.rgb += bloom * (1.0 - 0.5 * inside * c.a);
  col.rgb = min(col.rgb, vec3(1.0));
  col.a = max(col.a, max(col.r, max(col.g, col.b)));
  fragColor = col;
}`;

  class Screen {
    constructor(canvas) {
      this.canvas = canvas;
      this.gl = null;
      try {
        this.gl = canvas.getContext("webgl2", { alpha: true, premultipliedAlpha: true, antialias: false,
          depth: false, stencil: false, powerPreference: "low-power" });
      } catch (e) { this.gl = null; }
      if (this.gl && !this.setup()) this.gl = null;
      if (!this.gl) {
        this.ctx = canvas.getContext("2d");
        this.small = document.createElement("canvas");
        this.smallCtx = this.small.getContext("2d");
      }
      this.tw = 0; this.th = 0;
    }
    get kind() { return this.gl ? "webgl2" : "canvas"; }
    setup() {
      const gl = this.gl;
      const shader = (type, src) => {
        const s = gl.createShader(type);
        gl.shaderSource(s, src); gl.compileShader(s);
        return gl.getShaderParameter(s, gl.COMPILE_STATUS) ? s : null;
      };
      const vs = shader(gl.VERTEX_SHADER, VERTEX), fs = shader(gl.FRAGMENT_SHADER, FRAGMENT);
      if (!vs || !fs) return false;
      const prog = gl.createProgram();
      gl.attachShader(prog, vs); gl.attachShader(prog, fs); gl.linkProgram(prog);
      if (!gl.getProgramParameter(prog, gl.LINK_STATUS)) return false;
      gl.useProgram(prog);
      this.u = {};
      for (const n of ["cells", "cell", "device", "pulse", "glow", "source"]) this.u[n] = gl.getUniformLocation(prog, n);
      gl.uniform1i(this.u.source, 0);
      gl.uniform1f(this.u.glow, 1);
      this.vao = gl.createVertexArray();
      gl.bindVertexArray(this.vao);
      this.tex = gl.createTexture();
      gl.bindTexture(gl.TEXTURE_2D, this.tex);
      gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, gl.LINEAR_MIPMAP_LINEAR);
      gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MAG_FILTER, gl.LINEAR);
      gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_S, gl.CLAMP_TO_EDGE);
      gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_T, gl.CLAMP_TO_EDGE);
      gl.pixelStorei(gl.UNPACK_ALIGNMENT, 1);
      gl.clearColor(0, 0, 0, 0);
      return true;
    }
    // Draws the pixels as cells of `cell` points; `scale` is device pixels per point.
    draw(px, cell, scale, pulse) {
      const W = Math.round(px.w * cell * scale), H = Math.round(px.h * cell * scale);
      if (this.canvas.width !== W || this.canvas.height !== H) { this.canvas.width = W; this.canvas.height = H; }
      const bytes = new Uint8Array(px.data.buffer, px.data.byteOffset, px.w * px.h * 4);
      if (this.gl) {
        const gl = this.gl;
        gl.viewport(0, 0, W, H);
        gl.bindTexture(gl.TEXTURE_2D, this.tex);
        if (this.tw !== px.w || this.th !== px.h) {
          gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA8, px.w, px.h, 0, gl.RGBA, gl.UNSIGNED_BYTE, bytes);
          this.tw = px.w; this.th = px.h;
        } else {
          gl.texSubImage2D(gl.TEXTURE_2D, 0, 0, 0, px.w, px.h, gl.RGBA, gl.UNSIGNED_BYTE, bytes);
        }
        gl.generateMipmap(gl.TEXTURE_2D);
        gl.uniform2f(this.u.cells, px.w, px.h);
        gl.uniform1f(this.u.cell, cell);
        gl.uniform1f(this.u.device, cell * scale);
        gl.uniform1f(this.u.pulse, pulse);
        gl.clear(gl.COLOR_BUFFER_BIT);
        gl.drawArrays(gl.TRIANGLES, 0, 3);
        return;
      }
      // No WebGL 2: the same cells, enlarged without the glow.
      if (this.small.width !== px.w || this.small.height !== px.h) {
        this.small.width = px.w; this.small.height = px.h;
        this.image = this.smallCtx.createImageData(px.w, px.h);
        this.gaps = null;
      }
      this.image.data.set(bytes);
      this.smallCtx.putImageData(this.image, 0, 0);
      const ctx = this.ctx;
      ctx.clearRect(0, 0, W, H);
      ctx.imageSmoothingEnabled = false;
      ctx.drawImage(this.small, 0, 0, W, H);
      if (!this.gaps) {
        const tile = document.createElement("canvas"), s = Math.max(2, Math.round(cell * scale));
        tile.width = tile.height = s;
        const t = tile.getContext("2d");
        t.fillStyle = "#000";
        t.fillRect(0, 0, s, Math.max(1, Math.round(scale)));
        t.fillRect(0, 0, Math.max(1, Math.round(scale)), s);
        this.gaps = ctx.createPattern(tile, "repeat");
      }
      ctx.globalCompositeOperation = "destination-out";
      ctx.fillStyle = this.gaps;
      ctx.fillRect(0, 0, W, H);
      ctx.globalCompositeOperation = "source-over";
    }
  }

  // ---------- the music, from CymtX ----------
  // How far ahead of a frame's stream position its sound really is: the
  // encoder's buffer, and half the analysis window.
  const STREAM_LAG = 0.12;
  // Played this long after arriving when the computer is the speaker, so
  // network jitter never leaves the visual without a next frame.
  const LIVE_DELAY = 90;
  const decode = (b64, scale, offset) => {
    const s = atob(b64), out = new Float32Array(s.length);
    for (let i = 0; i < s.length; ++i) out[i] = (s.charCodeAt(i) - offset) / scale;
    return out;
  };

  class Feed {
    constructor() {
      this.source = null; this.key = ""; this.frames = []; this.offset = Infinity;
      this.out = { bands: new Float32Array(BANDS), pulse: 0, level: 0, wave: null, fresh: false };
    }
    // fps up to 30; wave for Phosphor; nonce names the phone's own stream.
    open(fps, wave, nonce) {
      const key = `${fps}|${wave ? 1 : 0}|${nonce || ""}`;
      if (key === this.key && this.source) return;
      this.close();
      this.key = key;
      this.frames = []; this.offset = Infinity;
      let url = `api/visual?fps=${fps}`;
      if (wave) url += "&wave=1";
      if (nonce) url += "&n=" + encodeURIComponent(nonce);
      this.source = new EventSource(url);
      this.source.onmessage = e => this.take(e.data);
    }
    close() { if (this.source) this.source.close(); this.source = null; this.key = ""; }
    get open_() { return !!this.source; }
    take(data) {
      const p = data.split(",");
      if (p.length < 5) return;
      const m = Number(p[0]), arrival = performance.now();
      // The lowest arrival-minus-sent seen is the clock difference plus the
      // quickest trip; it creeps up slowly so clock drift can't stick.
      this.offset = Math.min(this.offset + 0.02, arrival - m);
      this.frames.push({ m, s: Number(p[1]), pulse: Number(p[2]) / 255, level: Number(p[3]) / 255,
        bands: decode(p[4], 255, 0), wave: p[5] ? decode(p[5], 127, 128) : null });
      // Twelve seconds at 30 a second covers a phone well behind.
      if (this.frames.length > 360) this.frames.splice(0, this.frames.length - 360);
    }
    // The music as heard now: `heard` is the phone's place in its stream
    // (seconds), or null when the computer is the speaker.
    sample(heard) {
      const f = this.frames, out = this.out;
      out.fresh = f.length > 0;
      if (!f.length) return out;
      const byStream = heard !== null && f[f.length - 1].s >= 0;
      const key = byStream ? "s" : "m";
      const target = byStream ? heard - STREAM_LAG : performance.now() - this.offset - LIVE_DELAY;
      let j = f.length - 1;
      while (j > 0 && f[j][key] > target) --j;
      const a = f[j], b = f[Math.min(j + 1, f.length - 1)];
      const span = b[key] - a[key];
      const t = span > 0 ? clamp((target - a[key]) / span, 0, 1) : 0;
      for (let i = 0; i < BANDS; ++i) out.bands[i] = a.bands[i] + (b.bands[i] - a.bands[i]) * t;
      out.pulse = Math.max(a.pulse + (b.pulse - a.pulse) * t, 0);
      out.level = a.level + (b.level - a.level) * t;
      out.wave = t < 0.5 ? a.wave : b.wave;
      return out;
    }
  }

  // ---------- small pixel things ----------
  const NOISE = "█▓▒░#%&@$*+=<>/\\|";
  // Text that decrypts into place, left to right, like the desktop's
  // ScrambleText. Screen readers get the real text at once.
  function scramble(el, text, motion, duration = 420) {
    if (el._scramble) cancelAnimationFrame(el._scramble);
    el.textContent = "";
    if (!motion || !text) { el.textContent = text || ""; return; }
    const real = document.createElement("span");
    real.className = "sr"; real.textContent = text;
    const shown = document.createElement("span");
    shown.setAttribute("aria-hidden", "true");
    el.append(real, shown);
    const start = performance.now();
    let last = 0;
    const frame = now => {
      const p = Math.min(1, (now - start) / duration);
      if (p >= 1) { el._scramble = 0; el.textContent = text; return; }
      if (now - last >= 40) {
        last = now;
        const settled = Math.floor(p * text.length);
        let s = text.slice(0, settled);
        for (let i = settled; i < text.length; ++i)
          s += text[i] === " " ? " " : NOISE[(Math.random() * NOISE.length) | 0];
        shown.textContent = s;
      }
      el._scramble = requestAnimationFrame(frame);
    };
    el._scramble = requestAnimationFrame(frame);
  }

  // "CYMTX" in 5 x 7 square pixels with a drop shadow, after the desktop's
  // PixelWordmark: the pixels pour in, and every so often a row tears.
  const LETTERS = {
    C: ["01110", "10001", "10000", "10000", "10000", "10001", "01110"],
    Y: ["10001", "10001", "01010", "00100", "00100", "00100", "00100"],
    M: ["10001", "11011", "10101", "10101", "10001", "10001", "10001"],
    T: ["11111", "00100", "00100", "00100", "00100", "00100", "00100"],
    X: ["10001", "10001", "01010", "00100", "01010", "10001", "10001"],
  };
  function wordmark(word, cell, motion) {
    const NS = "http://www.w3.org/2000/svg";
    const svg = document.createElementNS(NS, "svg");
    const width = (word.length * 6) * cell, height = 8 * cell;
    svg.setAttribute("viewBox", `0 0 ${width} ${height}`);
    // Set here, not in markup: the page's CSP allows no inline style
    // attributes, and its icon rule would shrink it to 24 points.
    svg.style.width = width + "px"; svg.style.height = height + "px";
    svg.setAttribute("class", "wordmark");
    svg.setAttribute("role", "img");
    svg.setAttribute("aria-label", word);
    const rows = [];
    for (let y = 0; y < 7; ++y) {
      const g = document.createElementNS(NS, "g");
      rows.push(g); svg.append(g);
    }
    for (let l = 0; l < word.length; ++l) {
      const glyph = LETTERS[word[l]];
      if (!glyph) continue;
      for (let y = 0; y < 7; ++y)
        for (let x = 0; x < 5; ++x) {
          if (glyph[y][x] !== "1") continue;
          const px = (l * 6 + x) * cell, py = y * cell;
          const pixel = document.createElementNS(NS, "g");
          pixel.setAttribute("class", "px");
          if (motion) pixel.style.animationDelay = Math.round(Math.random() * 520 + (l * 6 + x) * 12) + "ms";
          const shadow = document.createElementNS(NS, "rect");
          shadow.setAttribute("x", px + cell); shadow.setAttribute("y", py + cell);
          shadow.setAttribute("width", cell); shadow.setAttribute("height", cell);
          shadow.setAttribute("class", "shade");
          const lit = document.createElementNS(NS, "rect");
          lit.setAttribute("x", px); lit.setAttribute("y", py);
          lit.setAttribute("width", cell); lit.setAttribute("height", cell);
          pixel.append(shadow, lit);
          rows[y].append(pixel);
        }
    }
    if (motion) {
      svg.classList.add("pour");
      const tear = () => {
        if (!svg.isConnected) return;
        const torn = [];
        const n = 1 + Math.floor(Math.random() * 3);
        for (let i = 0; i < n; ++i) {
          const g = rows[Math.floor(Math.random() * 7)];
          g.setAttribute("transform", `translate(${(Math.random() < 0.5 ? -1 : 1) * cell} 0)`);
          g.classList.add("torn");
          torn.push(g);
        }
        setTimeout(() => torn.forEach(g => { g.removeAttribute("transform"); g.classList.remove("torn"); }), 110);
        setTimeout(tear, 7000 + Math.random() * 6000);
      };
      setTimeout(tear, 7000 + Math.random() * 6000);
    }
    return svg;
  }

  // A row of square pixels for work in progress (the desktop's PixelLoader).
  function loader(count = 24) {
    const el = document.createElement("div");
    el.className = "pixload";
    el.setAttribute("role", "progressbar");
    el.setAttribute("aria-label", "Loading");
    for (let i = 0; i < count; ++i) {
      const b = document.createElement("i");
      b.style.animationDelay = (i * 55 - count * 55) + "ms";
      el.append(b);
    }
    return el;
  }

  // The playing song's tiny meter: lows, mids and highs as three columns of
  // four square pixels (the desktop's PixelEq).
  function meter() {
    const el = document.createElement("span");
    el.className = "peq";
    el.setAttribute("aria-hidden", "true");
    for (let c = 0; c < 3; ++c) {
      const col = document.createElement("i");
      col.dataset.lit = String([2, 3, 2][c]);
      for (let k = 0; k < 4; ++k) col.append(document.createElement("b"));
      el.append(col);
    }
    return el;
  }
  function setMeter(el, levels) {
    for (let c = 0; c < 3; ++c) {
      const lit = String(clamp(Math.round(1 + levels[c] * 5), 1, 4));
      const col = el.children[c];
      if (col && col.dataset.lit !== lit) col.dataset.lit = lit;
    }
  }

  return { MODES, Pixels, Screen, Feed, scramble, wordmark, loader, meter, setMeter };
})();
