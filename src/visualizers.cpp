#include "visualizers.h"

#include <QPainter>
#include <algorithm>
#include <cmath>
#include <cstring>

#include "visual.h"

namespace {
constexpr double Tau = 6.28318530717958647692;

// 4 x 4 ordered dither thresholds, 0..1.
constexpr float Bayer[4][4] = {{0 / 16.f, 8 / 16.f, 2 / 16.f, 10 / 16.f},
                               {12 / 16.f, 4 / 16.f, 14 / 16.f, 6 / 16.f},
                               {3 / 16.f, 11 / 16.f, 1 / 16.f, 9 / 16.f},
                               {15 / 16.f, 7 / 16.f, 13 / 16.f, 5 / 16.f}};

QRgb mixRgb(QRgb a, QRgb b, double t) {
    // Integer maths in 1/256ths: called for nearly every pixel of every frame.
    const int w = int(std::clamp(t, 0.0, 1.0) * 256.0 + 0.5);
    const auto m = [w](int x, int y) { return (x * (256 - w) + y * w + 128) >> 8; };
    return qRgb(m(qRed(a), qRed(b)), m(qGreen(a), qGreen(b)), m(qBlue(a), qBlue(b)));
}

}

PixelVisual::PixelVisual(QQuickItem *parent) : QQuickPaintedItem(parent) {
    setAntialiasing(false);
    setRenderTarget(QQuickPaintedItem::Image);
    setFillColor(Qt::transparent);
    m_caps.assign(Spectrum::Bands, 0.0f);
    m_capFall.assign(Spectrum::Bands, 0.0f);
    for (auto &c : m_palette)
        c = QColor("#FFD60A");
    rebuildRamp();
    connect(this, &QQuickItem::widthChanged, this, [this] { ensureSize(); });
    connect(this, &QQuickItem::heightChanged, this, [this] { ensureSize(); });
}

QString PixelVisual::modeName(int mode) {
    switch (mode) {
    case Skyline: return tr("Skyline");
    case Scope: return tr("Phosphor");
    case Ridges: return tr("Pulsar");
    case Waterfall: return tr("Waterfall");
    case Warp: return tr("Warp");
    case Aurora: return tr("Aurora");
    case Ring: return tr("Ring");
    case Ember: return tr("Ember");
    case Pond: return tr("Pond");
    case Lava: return tr("Lava");
    case Colony: return tr("Colony");
    default: return {};
    }
}

QObject *PixelVisual::spectrum() const { return m_spectrum; }

void PixelVisual::setSpectrum(QObject *spectrum) {
    auto *s = qobject_cast<Spectrum *>(spectrum);
    if (s == m_spectrum)
        return;
    m_spectrum = s;
    emit changed();
}

void PixelVisual::setMode(int mode) {
    mode = std::clamp(mode, 0, int(Count) - 1);
    if (mode == m_mode)
        return;
    m_mode = mode;
    // Trails and history belong to the visual that made them.
    std::fill(m_glow.begin(), m_glow.end(), 0.0f);
    std::fill(m_glowHue.begin(), m_glowHue.end(), 0.0f);
    std::fill(m_cells.begin(), m_cells.end(), uint8_t(0));
    std::fill(m_age.begin(), m_age.end(), uint8_t(0));
    m_history.clear();
    m_stars.clear();
    m_scroll = 0;
    m_cooldown = 0;
    emit changed();
    step(0, 0, 0.3, 0.3, 0.3, 0.3);
}

void PixelVisual::setPalette(const QStringList &palette) {
    if (palette == m_paletteNames)
        return;
    m_paletteNames = palette;
    for (size_t i = 0; i < m_palette.size(); ++i)
        m_palette[i] = QColor(palette.value(int(i), palette.value(0, "#FFD60A")));
    rebuildRamp();
    emit changed();
    update();
}

void PixelVisual::setWindow(const QColor &window) {
    if (window == m_window)
        return;
    m_window = window;
    rebuildRamp();
    emit changed();
    update();
}

void PixelVisual::setMiddle(double middle) {
    middle = std::clamp(middle, 0.1, 0.9);
    if (std::abs(middle - m_middle) < 1e-4)
        return;
    m_middle = middle;
    m_stars.clear();
    m_history.clear();
    emit changed();
}

void PixelVisual::ensureSize() {
    const int w = std::max(1, int(width())), h = std::max(1, int(height()));
    if (m_image.width() == w && m_image.height() == h)
        return;
    m_image = QImage(w, h, QImage::Format_ARGB32_Premultiplied);
    m_image.fill(Qt::transparent);
    m_glow.assign(size_t(w) * size_t(h), 0.0f);
    m_glowHue.assign(size_t(w) * size_t(h), 0.0f);
    m_cells.assign(size_t(w) * size_t(h), 0);
    m_cellsNext.assign(size_t(w) * size_t(h), 0);
    m_age.assign(size_t(w) * size_t(h), 0);
    m_history.clear();
    m_stars.clear();
}

float PixelVisual::random01() {
    m_seed ^= m_seed << 13;
    m_seed ^= m_seed >> 17;
    m_seed ^= m_seed << 5;
    return float(m_seed & 0xFFFFFF) / float(0x1000000);
}

float PixelVisual::band(double u) const {
    if (!m_spectrum)
        return 0;
    const auto &b = m_spectrum->bands();
    const double at = std::clamp(u, 0.0, 1.0) * (Spectrum::Bands - 1);
    const int i = int(at);
    const double f = at - i;
    return float(shaped(b[size_t(i)] * (1 - f) + b[size_t(std::min(i + 1, Spectrum::Bands - 1))] * f, m_floor));
}

// After dithering the ramp has only Steps + 1 shades, so they are blended
// here once per palette instead of for every pixel of every frame.
static constexpr int RampSteps = 9;

QRgb PixelVisual::ramp(double t, int x, int y) const {
    t = std::clamp(t, 0.0, 1.0);
    const double q = t * RampSteps + Bayer[y & 3][x & 3] - 0.5;
    return m_rampLut[size_t(std::clamp(int(std::floor(q + 0.5)), 0, RampSteps))];
}

void PixelVisual::rebuildRamp() {
    for (int k = 0; k <= RampSteps; ++k) {
        // Five stops from the theme: window, blue, magenta, accent, foreground.
        const double t = double(k) / RampSteps;
        const QRgb stops[5] = {m_window.rgb(), m_palette[2].rgb(), m_palette[3].rgb(), m_palette[0].rgb(),
                               mixRgb(m_palette[0].rgb(), m_palette[5].rgb(), 0.65)};
        const double s = t * 4;
        const int i = std::min(3, int(s));
        // The darkest stop stays close to the window so quiet parts recede.
        const double f = s - i;
        QRgb a = stops[i], b = stops[i + 1];
        if (i == 0)
            b = mixRgb(m_window.rgb(), stops[1], 0.55);
        if (i == 1)
            a = mixRgb(m_window.rgb(), stops[1], 0.55);
        m_rampLut[size_t(k)] = mixRgb(a, b, f);
    }
}

QRgb PixelVisual::tint(QRgb base, double v, int x, int y) const {
    static constexpr int Steps = 5;
    const double q = std::clamp(v, 0.0, 1.0) * Steps + Bayer[y & 3][x & 3] - 0.5;
    return mixRgb(m_window.rgb(), base, std::clamp(std::floor(q + 0.5) / Steps, 0.0, 1.0));
}

void PixelVisual::plot(int x, int y, QRgb c) {
    if (x < 0 || y < 0 || x >= m_image.width() || y >= m_image.height())
        return;
    reinterpret_cast<QRgb *>(m_image.scanLine(y))[x] = c;
}

void PixelVisual::fade(double keep) {
    for (auto &g : m_glow)
        g *= float(keep);
}

void PixelVisual::step(double dt, double pulse, double level, double low, double mid, double high) {
    ensureSize();
    if (m_image.isNull())
        return;
    m_time += dt;
    // A beat lights everything for a moment, then lets go quickly.
    m_flash = std::max(m_flash * std::exp(-dt / 0.12), pulse > 0.5 ? 1.0 : 0.0);
    // The floor under the bands follows the music's average over about a
    // second (see shaped()).
    if (m_spectrum && dt > 0) {
        double mean = 0;
        for (float b : m_spectrum->bands())
            mean += b;
        mean /= Spectrum::Bands;
        m_floor += (floorFor(mean) - m_floor) * (1 - std::exp(-dt / 0.8));
    }
    const In in{dt, pulse, level, low, mid, high};
    switch (m_mode) {
    case Skyline: drawSkyline(in); break;
    case Scope: drawScope(in); break;
    case Ridges: drawRidges(in); break;
    case Waterfall: drawWaterfall(in); break;
    case Warp: drawWarp(in); break;
    case Aurora: drawAurora(in); break;
    case Ring: drawRing(in); break;
    case Ember: drawEmber(in); break;
    case Pond: drawPond(in); break;
    case Lava: drawLava(in); break;
    case Colony: drawColony(in); break;
    default: break;
    }
    update();
}

void PixelVisual::paint(QPainter *painter) {
    if (!m_image.isNull())
        painter->drawImage(QRectF(0, 0, width(), height()), m_image);
}

// ---- Skyline: a mirrored spectrum, bass in the middle, with falling caps
// and a rippling reflection under a horizon line.
void PixelVisual::drawSkyline(const In &in) {
    const int w = m_image.width(), h = m_image.height();
    m_image.fill(Qt::transparent);
    const int horizon = int(h * 0.68);
    const double centre = w * m_middle;
    // The spectrum runs out from the middle over the nearer edge's distance;
    // past that (the far side of an off-centre skyline) it dies away.
    const double half = std::max(1.0, std::min(centre, w - centre));
    const double maxH = horizon - h * 0.08;
    for (int x = 0; x < w; ++x) {
        // Distance from the centre picks the band: bass in the middle.
        const double reach = std::abs(x - centre + 0.5) / half;
        const double u = std::min(1.0, reach);
        const int bi = std::clamp(int(u * (Spectrum::Bands - 1)), 0, Spectrum::Bands - 1);
        const double v = std::pow(band(u), 1.35) * std::clamp(1.0 - (reach - 1.0) * 2.5, 0.0, 1.0);
        const int top = horizon - int(std::lround(v * maxH));
        // Caps fall slowly after the bar drops away.
        float &cap = m_caps[size_t(bi)];
        float &fall = m_capFall[size_t(bi)];
        if (v >= cap) {
            cap = float(v);
            fall = 0;
        } else {
            fall += float(in.dt * 0.9);
            cap = std::max(float(v), cap - fall * float(in.dt) * 6);
        }
        // Coloured by how high a cell stands, not by how tall its bar is:
        // the city is deep blue at the street and only its towers reach
        // the accent, each with one hot cell at its tip.
        for (int y = top; y < horizon; ++y) {
            const double height = double(horizon - y) / maxH;
            const double tip = y == top && v > 0.12 ? 0.22 : 0.0;
            plot(x, y, ramp(0.22 + 0.56 * height + tip + 0.10 * m_flash, x, y));
        }
        // The cap, in the accent, a hair above the bar.
        const int capY = horizon - 2 - int(std::lround(cap * maxH));
        if (capY >= 0 && cap > 0.02)
            plot(x, capY, mixRgb(m_palette[0].rgb(), m_palette[5].rgb(), 0.35 * m_flash));
        // The reflection: dimmer, shorter, wobbling sideways on the beat.
        const int depth = int((horizon - top) * 0.45);
        for (int d = 1; d < depth && horizon + d < h; ++d) {
            const double fadeOut = 1.0 - double(d) / std::max(1, depth);
            const int wobble = int(std::lround(std::sin(d * 0.9 + m_time * 6) * in.pulse * 1.5));
            const int sx = std::clamp(x + wobble, 0, w - 1);
            if ((d + int(m_time * 20)) % 3 == 0)
                continue;   // water lines
            plot(sx, horizon + d, tint(m_palette[2].rgb(), 0.55 * fadeOut * (0.4 + v), sx, horizon + d));
        }
    }
    // The horizon itself.
    for (int x = 0; x < w; ++x)
        plot(x, horizon, tint(m_palette[1].rgb(), 0.35 + 0.5 * m_flash, x, horizon));
}

// ---- Phosphor: an oscilloscope trace that leaves a glowing trail, like a
// CRT, with a faint graticule. The beat warms the trace toward the accent.
void PixelVisual::drawScope(const In &in) {
    const int w = m_image.width(), h = m_image.height();
    fade(std::exp(-in.dt / 0.07));
    if (m_spectrum && !m_spectrum->wave().empty()) {
        const auto &wave = m_spectrum->wave();
        // Trigger on a rising zero crossing so the trace stands still on a tone.
        size_t start = wave.size() / 2;
        for (size_t i = wave.size() / 2; i + 1 < wave.size() && i < wave.size() / 2 + 600; ++i)
            if (wave[i] <= 0 && wave[i + 1] > 0) {
                start = i;
                break;
            }
        // About 15 ms of sound across the screen: a bass note's shape reads,
        // where a longer slice is a jagged band.
        const size_t span = std::min<size_t>(wave.size() - start, 720);
        // Automatic gain: the window's own peak fills about 80% of the height,
        // eased so the trace doesn't jump in size from one frame to the next.
        float peak = 0.02f;
        for (size_t i = start; i < start + span; ++i)
            peak = std::max(peak, std::abs(wave[i]));
        m_scroll += (peak - m_scroll) * (peak > m_scroll ? 0.5 : 0.06);
        const double gain = 0.40 * h / std::max(0.03, m_scroll);
        int px = -1, py = 0;
        for (int x = 0; x < w; ++x) {
            // Each column is the average of its slice of samples: a calm,
            // continuous line rather than one jagged sample per column.
            const size_t a = start + size_t(double(x) / w * span), b = start + size_t(double(x + 1) / w * span);
            float s = 0;
            for (size_t i = a; i < std::max(a + 1, b); ++i)
                s += wave[i];
            s /= float(std::max<size_t>(1, b - a));
            const int y = std::clamp(int(std::lround(h * 0.5 - s * gain)), 0, h - 1);
            // Join to the last point so steep edges stay continuous.
            if (px >= 0) {
                const int y0 = std::min(py, y), y1 = std::max(py, y);
                for (int yy = y0; yy <= y1; ++yy) {
                    float &g = m_glow[size_t(yy) * size_t(w) + size_t(x)];
                    g = std::min(1.0f, g + 0.9f);
                    m_glowHue[size_t(yy) * size_t(w) + size_t(x)] = float(m_flash);
                }
            }
            px = x;
            py = y;
        }
    }
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            const size_t i = size_t(y) * size_t(w) + size_t(x);
            float g = m_glow[i];
            // A soft bloom: each cell borrows a little from its neighbours.
            if (x > 0 && x + 1 < w && y > 0 && y + 1 < h)
                g = std::max(g, 0.35f * std::max({m_glow[i - 1], m_glow[i + 1], m_glow[i - size_t(w)], m_glow[i + size_t(w)]}));
            // A quiet graticule: every other cell of a few lines, and the centre line.
            const bool grid = ((x % std::max(8, w / 6) == 0) || (y % std::max(8, h / 4) == 0) || y == h / 2) && ((x + y) % 2 == 0);
            if (g < 0.04f) {
                plot(x, y, grid ? tint(m_palette[1].rgb(), y == h / 2 ? 0.22 : 0.12, x, y) : qRgba(0, 0, 0, 0));
                continue;
            }
            const QRgb trace = mixRgb(m_palette[1].rgb(), m_palette[0].rgb(), m_glowHue[i]);
            const QRgb hot = mixRgb(trace, m_palette[5].rgb(), std::max(0.0, double(g) - 0.75) * 2.4);
            plot(x, y, tint(hot, std::min(1.0, double(g) * 1.15), x, y));
        }
    }
}

// ---- Pulsar: stacked ridgelines of the spectrum's recent past, front ones
// hiding the ones behind, after the famous radio-pulsar plot. The newest
// line is at the front; a beat lights it in the accent.
void PixelVisual::drawRidges(const In &in) {
    const int w = m_image.width(), h = m_image.height();
    m_scroll += in.dt;
    if (m_history.empty() || m_scroll > 0.07) {
        m_scroll = 0;
        std::vector<float> row(static_cast<size_t>(w));
        for (int x = 0; x < w; ++x) {
            // Bass in the middle, falling off toward the edges like the plot,
            // with a little grain so quiet lines aren't ruler-flat.
            const double u = std::abs((x + 0.5) / w - m_middle) / std::min(m_middle, 1 - m_middle);
            const double bell = std::exp(-std::pow(u * 2.4, 2));
            const double grain = 0.05 * random01();
            row[size_t(x)] = float((std::pow(band(u * 0.8), 1.6) * 1.3 + grain) * bell);
        }
        m_history.push_back(std::move(row));
        const size_t lines = size_t(std::clamp(h / 5, 12, 26));
        while (m_history.size() > lines)
            m_history.erase(m_history.begin());
    }
    m_image.fill(Qt::transparent);
    const size_t n = m_history.size();
    if (!n)
        return;
    const double spacing = (h * 0.70) / double(std::max<size_t>(n, 12));
    const double amp = spacing * 7.0;
    // The lines span the peak's own width either side of it.
    const double halfSpan = std::min(m_middle, 1 - m_middle) * 0.86 * w;
    const int left = std::max(0, int(w * m_middle - halfSpan)), right = std::min(w, int(w * m_middle + halfSpan));
    std::vector<int> floor(size_t(w), h);   // lowest visible row per column, front lines first
    for (size_t k = 0; k < n; ++k) {
        // k = 0 is the newest, at the front (bottom).
        const auto &row = m_history[n - 1 - k];
        const int base = int(h * 0.92 - k * spacing);
        const double depth = 1.0 - double(k) / double(n);
        const bool newest = k == 0;
        int before = -1;
        for (int x = left; x < right; ++x) {
            const double lifted = row[size_t(x)] * amp;
            const int y = base - int(std::lround(lifted));
            // The peaks carry the light; the flat run either side is faint.
            const double rise = std::clamp(lifted / (spacing * 2.2), 0.0, 1.0);
            const QRgb c = newest ? mixRgb(m_palette[5].rgb(), m_palette[0].rgb(), 0.4 + 0.6 * m_flash)
                                  : mixRgb(m_palette[2].rgb(), mixRgb(m_palette[0].rgb(), m_palette[5].rgb(), 0.5), rise * depth);
            const double bright = (0.16 + 0.84 * rise) * (0.3 + 0.7 * depth) + (newest ? 0.25 : 0.0);
            // Joined to the last column, so a steep slope is a line and not
            // a scatter of dots.
            const int from = before < 0 ? y : std::min(y, before + (y > before ? 1 : 0));
            const int to = before < 0 ? y : std::max(y, before - (y < before ? 1 : 0));
            for (int yy = from; yy <= to; ++yy)
                if (yy < floor[size_t(x)])   // not hidden behind a nearer line
                    plot(x, yy, tint(c, std::min(1.0, bright), x, yy));
            before = y;
            // What lies under this line hides everything further back.
            floor[size_t(x)] = std::min(floor[size_t(x)], from);
        }
    }
}

// ---- Waterfall: a scrolling spectrogram, newest at the top, the theme's
// colours as heat. Each beat leaves a faint accent tick at the left edge.
void PixelVisual::drawWaterfall(const In &in) {
    const int w = m_image.width(), h = m_image.height();
    m_scroll += in.dt * 34;   // rows a second
    int rows = int(m_scroll);
    m_scroll -= rows;
    rows = std::min(rows, h);
    if (in.dt == 0)
        rows = 1;
    // Scroll the heat buffer down, then write the new rows at the top.
    if (rows > 0 && rows < h) {
        std::memmove(m_glow.data() + size_t(rows) * size_t(w), m_glow.data(), size_t(h - rows) * size_t(w) * sizeof(float));
        std::memmove(m_glowHue.data() + size_t(rows) * size_t(w), m_glowHue.data(),
                     size_t(h - rows) * size_t(w) * sizeof(float));
    }
    for (int r = 0; r < rows; ++r)
        for (int x = 0; x < w; ++x) {
            m_glow[size_t(r) * size_t(w) + size_t(x)] = std::pow(band((x + 0.5) / w), 2.4f) * 0.9f;
            m_glowHue[size_t(r) * size_t(w) + size_t(x)] = float(m_flash > 0.8 ? 1 : 0);
        }
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const size_t i = size_t(y) * size_t(w) + size_t(x);
            const double age = double(y) / h;
            const double v = m_glow[i] * (1.0 - 0.75 * age);
            if (x == 0 && m_glowHue[i] > 0.5) {
                plot(x, y, m_palette[0].rgb());
                continue;
            }
            plot(x, y, v < 0.08 ? qRgba(0, 0, 0, 0) : ramp(v, x, y));
        }
}

// ---- Warp: flying through a field of stars, faster as the music gets
// louder, with the spectrum as a ring of light at the far end of the tunnel.
void PixelVisual::drawWarp(const In &in) {
    const int w = m_image.width(), h = m_image.height();
    if (m_stars.empty())
        for (int i = 0; i < 260; ++i)
            m_stars.push_back({random01() * 2 - 1, random01() * 2 - 1, random01() * 0.95f + 0.05f, -1, -1});
    fade(std::exp(-in.dt / 0.09));
    const double speed = 0.18 + 1.1 * in.level + 1.8 * in.pulse;
    const double cx = w * m_middle, cy = h * 0.5, scale = std::min(w, h) * 0.5;
    for (auto &s : m_stars) {
        s.z -= float(speed * in.dt);
        if (s.z <= 0.02f) {
            s = {random01() * 2 - 1, random01() * 2 - 1, 1.0f, -1, -1};
            continue;
        }
        const double sx = cx + s.x / s.z * scale * 0.35, sy = cy + s.y / s.z * scale * 0.35;
        if (sx < 0 || sy < 0 || sx >= w || sy >= h) {
            s.z = 0;
            continue;
        }
        // The streak from where it was: longer when faster.
        const double angle = std::atan2(s.y, s.x);
        const float hue = float(std::fmod(angle / Tau + 1.0, 1.0));
        const int steps = s.px < 0 ? 1 : std::max(1, int(std::hypot(sx - s.px, sy - s.py)));
        for (int k = 0; k <= steps; ++k) {
            const double t = steps ? double(k) / steps : 1;
            const int x = int(s.px < 0 ? sx : s.px + (sx - s.px) * t);
            const int y = int(s.py < 0 ? sy : s.py + (sy - s.py) * t);
            if (x < 0 || y < 0 || x >= w || y >= h)
                continue;
            const size_t i = size_t(y) * size_t(w) + size_t(x);
            m_glow[i] = std::min(1.0f, m_glow[i] + float(0.25 + 0.75 * (1 - s.z)));
            m_glowHue[i] = hue;
        }
        s.px = float(sx);
        s.py = float(sy);
    }
    m_image.fill(Qt::transparent);
    // The ring: the spectrum around a circle, breathing with the beat.
    const double r0 = scale * (0.16 + 0.05 * in.pulse);
    for (int a = 0; a < 180; ++a) {
        const double t = a / 180.0;
        const double u = std::abs(t * 2 - 1);   // mirrored, bass at top and bottom
        const double r = r0 + band(u) * scale * 0.22;
        const double ang = t * Tau + m_time * 0.15;
        for (double rr = r0; rr <= r; rr += 1) {
            const int x = int(cx + std::cos(ang) * rr), y = int(cy + std::sin(ang) * rr);
            plot(x, y, ramp(0.35 + 0.65 * (rr - r0) / std::max(1.0, r - r0 + 1), x, y));
        }
    }
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const size_t i = size_t(y) * size_t(w) + size_t(x);
            if (m_glow[i] < 0.06f)
                continue;
            const QRgb base = m_glowHue[i] < 0.33f ? m_palette[1].rgb() : m_glowHue[i] < 0.66f ? m_palette[3].rgb()
                                                                                                 : m_palette[0].rgb();
            plot(x, y, tint(mixRgb(base, m_palette[5].rgb(), std::max(0.0, m_glow[i] - 0.7) * 2), m_glow[i], x, y));
        }
}

// ---- Aurora: curtains of light over a still, starry sky. The bands set how
// tall each fold of the curtain reaches; the beat brightens its lower edge.
void PixelVisual::drawAurora(const In &in) {
    const int w = m_image.width(), h = m_image.height();
    m_image.fill(Qt::transparent);
    // Stars: fixed per cell, twinkling slowly.
    for (int y = 0; y < int(h * 0.75); ++y)
        for (int x = 0; x < w; ++x) {
            const unsigned hsh = unsigned(x * 73856093u) ^ unsigned(y * 19349663u);
            if (hsh % 97 != 0)
                continue;
            const double tw = 0.5 + 0.5 * std::sin(m_time * (1.5 + (hsh % 7) * 0.3) + hsh);
            plot(x, y, tint(m_palette[5].rgb(), 0.25 + 0.4 * tw, x, y));
        }
    // Three curtains, each its own colour, speed and fold.
    const QRgb colours[3] = {m_palette[1].rgb(), m_palette[0].rgb(), m_palette[3].rgb()};
    for (int layer = 0; layer < 3; ++layer) {
        const double speed = 0.06 + 0.04 * layer;
        const double base = h * (0.62 + 0.07 * layer);
        for (int x = 0; x < w; ++x) {
            const double u = double(x) / w;
            const double drift = u + m_time * speed;
            const double fold = std::sin(drift * Tau * (1.3 + 0.4 * layer)) * 0.5 + 0.5;
            const double wave = std::sin(drift * Tau * 3.1 + m_time * 0.7 + layer) * 0.5 + 0.5;
            const double energy = band(std::fmod(drift * 0.7 + layer * 0.21, 1.0));
            const double reach = (0.18 + 0.55 * energy * (0.6 + 0.4 * fold)) * h;
            const double bottom = base + std::sin(drift * Tau * 2 + m_time) * h * 0.03;
            // Vertical rays: the curtain is made of fine folds of light (per
            // column, so worked out once here, not for every pixel).
            const double rays = 0.55 + 0.45 * std::sin(x * 1.7 + layer * 2.0 + std::sin(m_time * 0.9 + x * 0.21) * 2.0);
            const double column = (0.35 + 0.65 * wave) * (0.5 + 0.5 * in.level) * rays;
            const double span = std::max(1.0, reach);
            const int top = std::max(0, int(bottom - reach));
            // exp(-2.2 t) stepped down the column by one multiply per pixel.
            double falloff = std::exp(-2.2 * (bottom - top) / span);
            const double stepUp = std::exp(2.2 / span);
            for (int y = top; y <= int(bottom); ++y, falloff *= stepUp) {
                if (y >= h)
                    break;
                const double t = (bottom - y) / span;   // 0 at the lower edge
                double v = falloff * column;
                v += (t < 0.08 ? 0.45 : 0) * (0.4 + 0.6 * m_flash);    // the bright lower hem
                if (v < 0.1)
                    continue;
                const QRgb hem = mixRgb(colours[layer], m_palette[5].rgb(), t < 0.08 ? 0.4 * m_flash : 0);
                const QRgb now = reinterpret_cast<const QRgb *>(m_image.constScanLine(y))[x];
                const QRgb c = tint(hem, std::min(1.0, v), x, y);
                // Brighter curtain wins where they overlap.
                plot(x, y, qAlpha(now) && qGray(now) > qGray(c) ? now : c);
            }
        }
    }
    // A dark, still horizon with a faint reflection of the brightest curtain.
    const int ground = int(h * 0.86);
    for (int y = ground; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const int mirror = ground - (y - ground) * 2;
            const QRgb above = mirror >= 0 ? reinterpret_cast<const QRgb *>(m_image.constScanLine(mirror))[x] : 0;
            plot(x, y, qAlpha(above) && (x + y) % 2 ? mixRgb(m_window.rgb(), above, 0.3) : m_window.rgb());
        }
}

// ---- Ring: the ring of rays around the cover, one cell per pixel. A cell
// lights when its band reaches out that far; rays are mirrored left and
// right with the lows at the top, so the ring reads as one shape. A soft
// glow in the accent swells with the music, and on a hard beat a few rows
// tear sideways for a frame. Drawn like the other pixel visuals (a small
// image enlarged by the pixel grid), so it costs the same at any size.
void PixelVisual::drawRing(const In &in) {
    const int w = m_image.width(), h = m_image.height();
    m_image.fill(Qt::transparent);
    const double cx = w / 2.0, cy = h / 2.0;
    const double outer = std::min(w, h) / 2.0;
    const double inner = outer * 0.56;
    const double span = outer - inner;
    const int bands = Spectrum::Bands, rays = bands * 2;
    const bool calm = in.dt == 0;
    if (!calm)
        m_rotation += (0.0006 + in.level * 0.004) * in.dt * 60;
    const double r0 = inner + 1 + in.pulse * span * 0.05;
    const bool tearing = in.pulse > 0.72;
    const unsigned tearSeed = unsigned(m_rotation * 100000);
    const QRgb accent = m_palette[0].rgb();
    const double glowCore = std::clamp(0.08 + in.level * 0.35 + in.pulse * 0.2, 0.0, 0.55);
    for (int y = 0; y < h; ++y) {
        int shift = 0;
        if (tearing) {
            const unsigned hsh = (unsigned(y + 1000) * 2654435761u) ^ tearSeed;
            if (hsh % 9 == 0)
                shift = (hsh & 16) ? 1 : -1;
        }
        QRgb *row = reinterpret_cast<QRgb *>(m_image.scanLine(y));
        for (int x = 0; x < w; ++x) {
            const double dx = x + 0.5 - cx - shift, dy = y + 0.5 - cy;
            const double r = std::sqrt(dx * dx + dy * dy);
            if (r > outer || r < inner * 0.9)
                continue;
            double angle = std::atan2(dy, dx) + M_PI / 2 - m_rotation;
            angle = std::fmod(angle + 4 * M_PI, 2 * M_PI);
            const int i = std::clamp(int(angle / (2 * M_PI) * rays), 0, rays - 1);
            const int b = i < bands ? i : rays - 1 - i;
            const double v = calm ? 0.15 : band(double(b) / (bands - 1));
            const double reach = r0 + 1 + v * (span - 2) * (0.75 + in.pulse * 0.25);
            if (r >= r0 && r <= reach) {
                // Light leaving the cover: the accent at its foot, cooling
                // to the theme's cyan and dimming as it goes out, with a
                // hot cell at the tip of every ray that reaches far.
                const double along = (r - r0) / std::max(1.0, reach - r0);
                if (r > reach - 1.2 && v > 0.3) {
                    row[x] = mixRgb(accent, m_palette[5].rgb(), 0.35 + 0.5 * v);
                } else {
                    const QRgb colour = mixRgb(accent, m_palette[1].rgb(), along * 0.8);
                    row[x] = tint(colour, std::clamp(0.95 - along * 0.6 + in.pulse * 0.15, 0.0, 1.0), x, y);
                }
            } else {
                // The glow: dim and smooth (dithering a faint glow only
                // makes a checkerboard), fading out to the rim.
                const double g = glowCore * (1.0 - std::clamp((r - inner * 0.9) / (outer - inner * 0.9), 0.0, 1.0));
                if (g > 0.03)
                    row[x] = mixRgb(m_window.rgb(), accent, g);
            }
        }
    }
}

// Where across the spectrum (0..1) the loudest band is right now.
double PixelVisual::loudestBand() const {
    if (!m_spectrum)
        return 0;
    const auto &b = m_spectrum->bands();
    const auto top = std::max_element(b.begin(), b.end());
    return double(top - b.begin()) / (Spectrum::Bands - 1);
}

// How many fixed-rate simulation steps this frame owes: the sims below move
// the same speed at 30 frames a second (the phone) and 144 (a fast monitor).
// A held frame (dt 0) still runs one, so a fresh visual isn't empty.
int PixelVisual::substeps(const In &in, double rate, int most) {
    if (in.dt <= 0)
        return 1;
    m_scroll += in.dt * rate;
    const int n = int(m_scroll);
    m_scroll -= n;
    return std::min(n, most);
}

// ---- Ember: a fire fed from below by the spectrum, the bass in the middle.
// The bed is speckled with hot spots (more where the music is loud); each
// cell rises from the average of the cells under it, cooling, so the hot
// spots grow into flames that lick, merge and break up. A beat flares.
void PixelVisual::drawEmber(const In &in) {
    const int w = m_image.width(), h = m_image.height();
    const double centre = w * m_middle, half = std::max(1.0, std::min(centre, w - centre));
    const int steps = substeps(in, 60, 4);
    const double cool = (1.6 - 0.9 * in.level) / h;   // louder burns taller
    float *g = m_glow.data();
    for (int s = 0; s < steps; ++s) {
        for (int y = 0; y < h - 1; ++y) {
            float *row = g + size_t(y) * size_t(w);
            const float *below = row + w, *below2 = g + size_t(std::min(y + 2, h - 1)) * size_t(w);
            for (int x = 0; x < w; ++x) {
                const int l = x > 0 ? x - 1 : x, r = x < w - 1 ? x + 1 : x;
                const float avg = (below[l] + below[x] + below[r] + below2[x]) * 0.25f;
                row[x] = std::max(0.0f, avg * 0.995f - float(cool * random01() * 2.0));
            }
        }
        float *feed = g + size_t(h - 1) * size_t(w);
        for (int x = 0; x < w; ++x) {
            const double reach = std::abs(x - centre + 0.5) / half;
            const double v = std::pow(band(std::min(1.0, reach)), 1.2) * std::clamp(1 - (reach - 1) * 2.5, 0.0, 1.0);
            const bool hot = random01() < 0.3 + 0.55 * v + 0.3 * m_flash;
            feed[x] = hot ? float(std::min(1.0, 0.85 + 0.6 * v + 0.4 * m_flash)) : 0.05f;
        }
    }
    // The bed itself (the last row) is hidden: it shows the row above. The
    // faint haze between flames is left out, so the flames have edges.
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const float v = g[size_t(std::min(y, h - 2)) * size_t(w) + size_t(x)];
            plot(x, y, v < 0.15f ? qRgba(0, 0, 0, 0) : ramp((v - 0.08) * 1.3, x, y));
        }
}

// ---- Pond: a still surface, lit from the side. A beat lets a drop fall where
// the music is loudest; the highs keep a light rain going. Waves run, cross
// and fade by the wave equation (two height fields, the last and this one).
void PixelVisual::pondDrop(double x, double y, double radius, double strength) {
    const int w = m_image.width(), h = m_image.height();
    for (int dy = -int(radius); dy <= int(radius); ++dy)
        for (int dx = -int(radius); dx <= int(radius); ++dx) {
            const int px = int(x) + dx, py = int(y) + dy;
            const double d = std::hypot(dx, dy) / std::max(1.0, radius);
            if (px < 1 || py < 1 || px >= w - 1 || py >= h - 1 || d > 1)
                continue;
            m_glow[size_t(py) * size_t(w) + size_t(px)] -= float(strength * (1 - d * d));
        }
}

void PixelVisual::drawPond(const In &in) {
    const int w = m_image.width(), h = m_image.height();
    if (w < 3 || h < 3)
        return;
    m_cooldown -= in.dt;
    if (in.pulse > 0.5 && m_cooldown <= 0) {
        // Across: where the loudest band sits (mirrored about the middle).
        const double u = loudestBand();
        const double side = random01() < 0.5 ? -1 : 1;
        const double x = std::clamp(w * m_middle + side * u * w * 0.45 + (random01() - 0.5) * w * 0.15, 2.0, w - 3.0);
        pondDrop(x, 2 + random01() * (h - 4), 1.5 + 2.0 * in.low, 1.2 + 1.2 * in.low);
        m_cooldown = 0.16;
    }
    if (random01() < in.dt * (1 + 6 * in.high))
        pondDrop(1 + random01() * (w - 2), 1 + random01() * (h - 2), 1, 0.35 + 0.4 * in.high);
    const int steps = substeps(in, 50, 4);
    for (int s = 0; s < steps; ++s) {
        // next = (sum of the four neighbours) / 2 - last; damped. Written over
        // the last field, which then becomes this one.
        float *now = m_glow.data(), *last = m_glowHue.data();
        for (int y = 1; y < h - 1; ++y)
            for (int x = 1; x < w - 1; ++x) {
                const size_t i = size_t(y) * size_t(w) + size_t(x);
                last[i] = ((now[i - 1] + now[i + 1] + now[i - size_t(w)] + now[i + size_t(w)]) * 0.5f - last[i]) * 0.975f;
            }
        std::swap(m_glow, m_glowHue);
    }
    // Light from the upper left: a slope facing it shines, the rest is the
    // water (transparent), so the cover's colours show through as the pond.
    const float *z = m_glow.data();
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            if (x < 1 || y < 1 || x >= w - 1 || y >= h - 1) {
                plot(x, y, qRgba(0, 0, 0, 0));
                continue;
            }
            const size_t i = size_t(y) * size_t(w) + size_t(x);
            const double slope = (z[i + 1] - z[i - 1]) + (z[i + size_t(w)] - z[i - size_t(w)]);
            const double v = slope * 1.6 + std::abs(z[i]) * 0.5;
            plot(x, y, v < 0.08 ? qRgba(0, 0, 0, 0) : ramp(0.18 + 0.82 * std::min(1.0, v) + 0.08 * m_flash, x, y));
        }
}

// ---- Lava: a lamp of slow, soft blobs that meet and part. Each blob is a
// part of the spectrum and swells with it: the bass blobs heavy and low, the
// treble small and quick. Where they meet they merge into one shape.
void PixelVisual::drawLava(const In &in) {
    const int w = m_image.width(), h = m_image.height();
    constexpr int Blobs = 7;
    if (m_stars.size() != size_t(Blobs))
        for (int i = int(m_stars.size()); i < Blobs; ++i)   // x, y: phases; z: speed; px, py: unused
            m_stars.push_back({random01() * float(Tau), random01() * float(Tau), 0.6f + random01() * 0.8f, 0, 0});
    m_rotation += in.dt * (0.35 + 0.6 * in.level);   // the lamp warms with the music
    const double unit = std::min(w, h);
    double bx[Blobs], by[Blobs], br2[Blobs];
    QRgb colour[Blobs];
    const QRgb hues[4] = {m_palette[2].rgb(), m_palette[3].rgb(), m_palette[0].rgb(), m_palette[1].rgb()};
    for (int i = 0; i < Blobs; ++i) {
        const auto &s = m_stars[size_t(i)];
        const double u = (i + 0.5) / Blobs;          // its part of the spectrum
        const double t = m_rotation * s.z * (1.3 - 0.6 * (1 - u));
        // Lows sink, highs rise: each blob wanders round its own level.
        const double home = 0.72 - 0.44 * u;
        bx[i] = w * m_middle + std::sin(t * 0.7 + s.x) * w * 0.34;
        by[i] = h * (home + 0.22 * std::sin(t + s.y));
        const double r = unit * ((0.13 - 0.05 * u) + 0.10 * band(u) + (u < 0.3 ? 0.03 * in.pulse : 0));
        br2[i] = r * r;
        colour[i] = hues[i % 4];
    }
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            double field = 0, best = 0;
            int owner = 0;
            for (int i = 0; i < Blobs; ++i) {
                const double dx = x + 0.5 - bx[i], dy = y + 0.5 - by[i];
                const double f = br2[i] / (dx * dx + dy * dy + 1.0);
                field += f;
                if (f > best) {
                    best = f;
                    owner = i;
                }
            }
            if (field < 0.72) {
                plot(x, y, qRgba(0, 0, 0, 0));
                continue;
            }
            // A dim rim just outside the edge, the body, then a hot core.
            const double v = field < 1.0 ? 0.3 : std::min(1.0, 0.55 + (field - 1.0) * 0.35 + 0.1 * m_flash);
            const QRgb base = mixRgb(colour[owner], m_palette[5].rgb(), field > 2.6 ? 0.45 : 0.0);
            plot(x, y, tint(base, v, x, y));
        }
}

// ---- Colony: Conway's Life, kept alive by the music. Each beat drops a
// small seed (a glider, an R-pentomino or an acorn) where the loudest band
// sits; the highs scatter a few loose cells. Cells shine while young and
// fade as they age; a dying cell leaves a short trail.
void PixelVisual::colonyStamp(int x, int y, int pattern) {
    static const std::vector<std::pair<int, int>> shapes[3] = {
        {{1, 0}, {2, 1}, {0, 2}, {1, 2}, {2, 2}},                         // glider
        {{1, 0}, {2, 0}, {0, 1}, {1, 1}, {1, 2}},                         // R-pentomino
        {{1, 0}, {3, 1}, {0, 2}, {1, 2}, {4, 2}, {5, 2}, {6, 2}},         // acorn
    };
    const int w = m_image.width(), h = m_image.height();
    const bool flip = random01() < 0.5;
    for (const auto &[dx, dy] : shapes[pattern % 3]) {
        const int px = ((x + (flip ? -dx : dx)) % w + w) % w, py = ((y + dy) % h + h) % h;
        m_cells[size_t(py) * size_t(w) + size_t(px)] = 1;
    }
}

void PixelVisual::drawColony(const In &in) {
    const int w = m_image.width(), h = m_image.height();
    if (w < 8 || h < 8)
        return;
    const size_t n = size_t(w) * size_t(h);
    m_cooldown -= in.dt;
    int alive = 0;
    for (uint8_t c : m_cells)
        alive += c;
    // An empty or dying board gets a fresh scatter, so it is never blank.
    if (alive < int(n / 60))
        for (int k = 0; k < 6; ++k)
            colonyStamp(int(random01() * w), int(random01() * h), int(random01() * 3));
    if (in.pulse > 0.5 && m_cooldown <= 0) {
        const double u = loudestBand();
        const double side = random01() < 0.5 ? -1 : 1;
        colonyStamp(int(w * m_middle + side * u * w * 0.45), int(random01() * h), int(random01() * 3));
        m_cooldown = 0.2;
    }
    for (int k = int(in.high * 4 * random01()); k > 0; --k)
        m_cells[size_t(random01() * float(n - 1))] = 1;
    // Generations a second: quicker when the music is louder.
    m_rotation += in.dt * (6 + 10 * in.level);
    int gens = in.dt <= 0 ? 0 : int(m_rotation);
    m_rotation -= gens;
    gens = std::min(gens, 3);
    fade(std::exp(-in.dt / 0.45));
    for (int g = 0; g < gens; ++g) {
        for (int y = 0; y < h; ++y) {
            const int up = (y + h - 1) % h, down = (y + 1) % h;
            for (int x = 0; x < w; ++x) {
                const int l = (x + w - 1) % w, r = (x + 1) % w;
                const uint8_t *a = m_cells.data();
                const int count = a[up * w + l] + a[up * w + x] + a[up * w + r] + a[y * w + l] + a[y * w + r]
                                + a[down * w + l] + a[down * w + x] + a[down * w + r];
                const size_t i = size_t(y) * size_t(w) + size_t(x);
                const uint8_t next = (count == 3 || (count == 2 && a[i])) ? 1 : 0;
                m_cellsNext[i] = next;
                if (a[i] && !next)
                    m_glow[i] = 1.0f;   // the trail of a cell that just died
                m_age[i] = next ? uint8_t(std::min(255, m_age[i] + 1)) : 0;
            }
        }
        std::swap(m_cells, m_cellsNext);
    }
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const size_t i = size_t(y) * size_t(w) + size_t(x);
            if (m_cells[i]) {
                // Newborn cells shine near the top of the ramp, old ones settle.
                const double youth = std::exp(-m_age[i] / 14.0);
                plot(x, y, ramp(0.5 + 0.45 * youth + 0.1 * m_flash, x, y));
            } else if (m_glow[i] > 0.12f) {
                plot(x, y, tint(m_palette[2].rgb(), m_glow[i] * 0.55, x, y));
            } else {
                plot(x, y, qRgba(0, 0, 0, 0));
            }
        }
}
