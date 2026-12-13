"use strict";
// The phone's colours from the computer's Omarchy theme, worked out like
// the desktop's Style.qml: surfaces are the theme's background stepped
// toward its foreground, and every text colour is moved toward black or
// white until it reads at 7:1 (WCAG AAA) on every surface it sits on.
// Plain functions, no page access, so the C++ tests can run it too.
(function (root) {
  const hexOf = c => {
    const m = /^#?([0-9a-f]{6})$/i.exec(String(c || "").trim());
    return m ? "#" + m[1].toLowerCase() : null;
  };
  const rgb = hex => { const n = parseInt(hex.slice(1), 16); return [n >> 16, (n >> 8) & 255, n & 255]; };
  const toHex = a => "#" + a.map(v => Math.round(Math.min(255, Math.max(0, v))).toString(16).padStart(2, "0")).join("");
  // a, moved t of the way to b.
  const mix = (a, b, t) => { const x = rgb(a), y = rgb(b); return toHex(x.map((v, i) => v + (y[i] - v) * t)); };
  function luminance(hex) {
    const lin = v => { v /= 255; return v <= 0.04045 ? v / 12.92 : ((v + 0.055) / 1.055) ** 2.4; };
    const [r, g, b] = rgb(hex);
    return 0.2126 * lin(r) + 0.7152 * lin(g) + 0.0722 * lin(b);
  }
  function ratio(a, b) {
    const x = luminance(a), y = luminance(b);
    return (Math.max(x, y) + 0.05) / (Math.min(x, y) + 0.05);
  }
  const worst = (c, surfaces) => Math.min(...surfaces.map(s => ratio(c, s)));
  // Moves c toward ink in small steps, keeping as much hue as it can,
  // until it reads at min on every surface.
  function readable(c, ink, surfaces, min) {
    for (let i = 0; i < 60 && worst(c, surfaces) < min; ++i) c = mix(c, ink, 0.08);
    return worst(c, surfaces) >= min ? c : ink;
  }
  // A fill for buttons: moved away from whichever of black or white reads
  // better on it until that text reaches 7:1.
  function fill(c) {
    const black = "#000000", white = "#ffffff";
    const darkText = ratio(black, c) >= ratio(white, c);
    for (let i = 0; i < 60 && Math.max(ratio(black, c), ratio(white, c)) < 7; ++i) c = mix(c, darkText ? white : black, 0.08);
    return { fill: c, ink: ratio(black, c) >= ratio(white, c) ? black : white };
  }

  const FALLBACK = { background: "#0d0c10", foreground: "#ece8f2", accent: "#c792ea" };

  function derive(theme) {
    theme = theme || {};
    let bg = hexOf(theme.background) || FALLBACK.background;
    const dark = ratio(bg, "#ffffff") >= ratio(bg, "#000000");
    const ink = dark ? "#ffffff" : "#000000";
    let fg = hexOf(theme.foreground) || FALLBACK.foreground;
    if (ratio(fg, bg) < 3) fg = ink;
    // A mid-tone background can't carry 7:1 text in any colour: deepen it
    // (darker on dark themes, lighter on light ones) until it can.
    for (let i = 0; i < 60 && ratio(ink, mix(bg, fg, 0.11)) < 7.5; ++i) bg = mix(bg, dark ? "#000000" : "#ffffff", 0.08);
    const raised = mix(bg, fg, 0.06), raised2 = mix(bg, fg, 0.11), line = mix(bg, fg, 0.2);
    const surfaces = [bg, raised, raised2];
    const accent = hexOf(theme.accent) || FALLBACK.accent;
    const button = fill(accent);
    const vars = {
      "--bg": bg,
      "--raised": raised,
      "--raised2": raised2,
      "--line": line,
      "--text": readable(fg, ink, surfaces, 7),
      "--muted": readable(mix(fg, bg, 0.3), ink, surfaces, 7),
      "--accent": button.fill,
      "--on-accent": button.ink,
      "--accent-text": readable(accent, ink, surfaces, 7),
    };
    // The visuals add light, so they keep a dark stage on light themes.
    return { vars, dark, stage: dark ? bg : FALLBACK.background, surfaces };
  }

  root.CymtxLook = { derive, ratio, mix, hexOf };
})(typeof window !== "undefined" ? window : this);
