import QtQuick
import QtQuick.Controls
import CymtX

// The library as a word cloud of artists, each name as big as their song
// count; the most played glow in the accent. The words fall in from all
// sides under a gravity that pulls wider than tall, bump and slide off one
// another, and pack into a cloud, heaviest at the heart. Throw a word and it
// shoves the rest aside and drifts back. Click a name to search for it.
Item {
    id: root
    property var items: []
    signal searchFor(string text)

    readonly property int maxWords: 300
    readonly property int smallest: 14
    readonly property int largest: 72
    property var words: []
    property var s: null
    onItemsChanged: build()
    Component.onCompleted: build()

    TextMetrics { id: metrics; font.weight: Font.Bold }

    function build() {
        const by = {}
        for (const it of items)
            for (const k of Style.credited(it.artist)) {
                const w = by[k] || (by[k] = { name: k, songs: 0, albums: 0, plays: 0 })
                w.songs += it.tracks; w.albums += 1; w.plays += it.plays
            }
        const list = Object.values(by).sort((a, b) => b.songs - a.songs).slice(0, maxWords)
        const n = list.length
        const st = {
            n: n, x: new Float64Array(n), y: new Float64Array(n), vx: new Float64Array(n), vy: new Float64Array(n),
            hw: new Float64Array(n), hh: new Float64Array(n), m: new Float64Array(n),
            order: [], items: [], held: -1, hx: 0, hy: 0, heat: 1
        }
        if (n) {
            const hi = list[0].songs, lo = list[n - 1].songs
            const ranks = list.map(w => w.plays).sort((a, b) => b - a)
            const hotPlays = Math.max(1, ranks[Math.min(n - 1, Math.floor(n * 0.15))])
            const golden = Math.PI * (3 - Math.sqrt(5))
            list.forEach((w, i) => {
                const f = hi > lo ? Math.sqrt((w.songs - lo) / (hi - lo)) : 1
                w.size = Math.round(smallest + (largest - smallest) * f)
                metrics.font.pixelSize = w.size
                metrics.text = Style.artistName(w.name)
                w.w = metrics.advanceWidth + w.size * 0.5
                w.h = w.size * 1.3
                w.hot = w.plays > 0 && w.plays >= hotPlays
                st.hw[i] = w.w / 2; st.hh[i] = w.h / 2; st.m[i] = w.w * w.h
                // Out on a wide ring, the biggest nearest; they fall inward.
                const r = 500 + 40 * Math.sqrt(i) * 6, a = i * golden
                st.x[i] = 1.6 * r * Math.cos(a); st.y[i] = r * Math.sin(a)
                st.order.push(i)
            })
        }
        if (!Style.motion) {
            for (let t = 0; t < 700; ++t) step(st, 1 / 60)
            st.heat = 0
        }
        words = []      // fresh delegates, registered with the new state
        s = st
        cloudPort.follow = true
        words = list
        draw()
        clock.awake = Style.motion && n > 0
    }

    // One tick: gravity toward the middle, then pairs that overlap are pushed
    // apart along the shallower axis, the lighter word moving more; found by
    // sweeping words sorted by their left edge, so it stays near O(n log n).
    function step(st, dt) {
        const n = st.n, x = st.x, y = st.y, vx = st.vx, vy = st.vy, hw = st.hw, hh = st.hh, m = st.m
        st.heat = Math.max(st.heat * 0.99, st.held >= 0 ? 0.4 : 0)
        const g = 900 * (0.25 + st.heat)
        for (let i = 0; i < n; ++i) {
            if (i === st.held) continue
            vx[i] -= x[i] * g * 0.0009 * dt * 60
            vy[i] -= y[i] * g * 0.0016 * dt * 60
            vx[i] *= 0.86; vy[i] *= 0.86
            x[i] += vx[i] * dt; y[i] += vy[i] * dt
        }
        if (st.held >= 0) {
            const h = st.held
            vx[h] = (st.hx - x[h]) / dt; vy[h] = (st.hy - y[h]) / dt
            x[h] = st.hx; y[h] = st.hy
        }
        const order = st.order
        for (let i = 1; i < n; ++i) {   // insertion sort: nearly sorted already
            const v = order[i], key = x[v] - hw[v]
            let j = i - 1
            while (j >= 0 && x[order[j]] - hw[order[j]] > key) { order[j + 1] = order[j]; --j }
            order[j + 1] = v
        }
        for (let pass = 0; pass < 3; ++pass)
            for (let a = 0; a < n; ++a) {
                const i = order[a], right = x[i] + hw[i]
                for (let b = a + 1; b < n; ++b) {
                    const j = order[b]
                    if (x[j] - hw[j] >= right) break
                    const ox = hw[i] + hw[j] - Math.abs(x[i] - x[j])
                    const oy = hh[i] + hh[j] - Math.abs(y[i] - y[j])
                    if (ox <= 0 || oy <= 0) continue
                    // The held word is immovable; otherwise by weight.
                    let wi = m[j] / (m[i] + m[j]), wj = 1 - wi
                    if (i === st.held) { wi = 0; wj = 1 } else if (j === st.held) { wi = 1; wj = 0 }
                    if (ox < oy * 1.6) {
                        const sgn = x[i] < x[j] ? -1 : 1
                        x[i] += sgn * ox * wi; x[j] -= sgn * ox * wj
                        const rv = (vx[i] - vx[j]) * 0.5
                        vx[i] -= rv * wi; vx[j] += rv * wj
                    } else {
                        const sgn = y[i] < y[j] ? -1 : 1
                        y[i] += sgn * oy * wi; y[j] -= sgn * oy * wj
                        const rv = (vy[i] - vy[j]) * 0.5
                        vy[i] -= rv * wi; vy[j] += rv * wj
                    }
                }
            }
        let fast = 0
        for (let i = 0; i < n; ++i) fast = Math.max(fast, Math.abs(vx[i]) + Math.abs(vy[i]))
        return fast > 4 || st.heat > 0.05 || st.held >= 0
    }

    function draw() {
        const st = s
        if (!st || !st.n) return
        let x0 = Infinity, y0 = Infinity, x1 = -Infinity, y1 = -Infinity
        for (let i = 0; i < st.n; ++i) {
            const it = st.items[i]
            if (it) { it.x = st.x[i] - st.hw[i]; it.y = st.y[i] - st.hh[i] }
            x0 = Math.min(x0, st.x[i] - st.hw[i]); x1 = Math.max(x1, st.x[i] + st.hw[i])
            y0 = Math.min(y0, st.y[i] - st.hh[i]); y1 = Math.max(y1, st.y[i] + st.hh[i])
        }
        if (cloudPort.follow)
            cloudPort.bounds = Qt.rect(x0, y0, x1 - x0, y1 - y0)
    }

    Sim {
        id: clock
        shown: root.visible
        onStep: dt => { awake = root.step(root.s, dt) }
        onDraw: root.draw()
    }

    MapViewport {
        id: cloudPort
        anchors.fill: parent
        maxScale: 2

        Repeater {
            model: root.words
            delegate: Text {
                id: word
                required property var modelData
                required property int index
                Component.onCompleted: root.s.items[index] = word
                width: modelData.w
                height: modelData.h
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
                textFormat: Text.PlainText
                text: Style.artistName(modelData.name)
                font.pixelSize: modelData.size
                font.weight: Font.Bold
                color: lit ? Style.accent : modelData.hot ? Style.accentText : index % 3 === 2 ? Style.muted : Style.text
                activeFocusOnTab: true
                z: drag.active ? 10 : 0
                readonly property bool lit: wordHover.hovered || activeFocus || drag.active
                scale: lit && Style.motion ? 1.08 : 1
                Behavior on scale { NumberAnimation { duration: Style.quick; easing.type: Easing.OutBack } }
                ToolTip.visible: lit && !drag.active
                ToolTip.delay: 250
                ToolTip.text: qsTr("%n albums", "", modelData.albums) + " · " + qsTr("%n songs", "", modelData.songs)
                              + (modelData.plays > 0 ? " · " + qsTr("%n plays", "", modelData.plays) : "")
                HoverHandler { id: wordHover; cursorShape: Qt.PointingHandCursor }
                TapHandler { onTapped: root.searchFor(word.modelData.name) }
                DragHandler {
                    id: drag
                    target: null
                    cursorShape: Qt.ClosedHandCursor
                    onActiveChanged: {
                        const st = root.s
                        if (active) {
                            const p = cloudPort.toWorld(centroid.scenePosition)
                            st.held = word.index; st.hx = p.x; st.hy = p.y
                            clock.awake = true
                        } else {
                            st.held = -1
                            st.vx[word.index] = centroid.velocity.x / cloudPort.world.scale
                            st.vy[word.index] = centroid.velocity.y / cloudPort.world.scale
                            st.heat = Math.max(st.heat, 0.3)
                            clock.awake = true
                        }
                    }
                    onCentroidChanged: if (active) {
                        const p = cloudPort.toWorld(centroid.scenePosition)
                        root.s.hx = p.x; root.s.hy = p.y
                    }
                }
                Keys.onReturnPressed: root.searchFor(modelData.name)
                Keys.onEnterPressed: root.searchFor(modelData.name)
                Accessible.role: Accessible.Button
                Accessible.name: text + ", " + qsTr("%n songs", "", modelData.songs)
            }
        }
    }
}
