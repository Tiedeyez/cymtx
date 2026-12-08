import QtQuick
import QtQuick.Controls
import CymtX

// The library as a galaxy. Covers start on a sunflower spiral, the albums
// with the most songs and plays biggest and nearest the core, and orbit it:
// each is carried by a flow that turns faster near the middle (a flat
// rotation curve, as real galaxies have), so the spiral slowly winds into
// arms. Covers that meet bump apart, and a soft spring keeps each near its
// own orbit. Throw one and it slings out and falls back into the flow. The
// galaxy eases to a stop while the pointer is on a cover, so it can be read
// and clicked.
Item {
    id: root
    property var items: []
    signal openAlbum(string albumId)

    readonly property int maxAlbums: 1500
    readonly property real speed: 22       // orbital speed at the rim, px/s
    property var stars: []
    property var orbits: []
    property real far: 1
    property var s: null
    property int hovering: 0       // covers under the pointer or focused
    onHoveringChanged: if (hovering === 0 && Style.motion) clock.awake = true
    onItemsChanged: build()
    Component.onCompleted: build()

    function build() {
        const list = items.slice(0, maxAlbums)
        const weight = it => it.tracks + it.plays
        list.sort((a, b) => weight(b) - weight(a))
        const most = Math.max(1, ...list.map(weight))
        const golden = Math.PI * (3 - Math.sqrt(5))
        const n = list.length
        const st = {
            n: n, items: [], held: -1, hx: 0, hy: 0, time: 1,
            x: new Float64Array(n), y: new Float64Array(n), vx: new Float64Array(n), vy: new Float64Array(n),
            r0: new Float64Array(n), rad: new Float64Array(n), order: []
        }
        const out = []
        let area = 0, edge = 0
        list.forEach((it, i) => {
            const size = 28 + 68 * Math.sqrt(weight(it) / most)
            const room = (size + 10) * (size + 10) * 1.15
            area += room
            const r = Math.sqrt(Math.max(0, area - room / 2) / Math.PI)
            const a = i * golden
            st.x[i] = r * Math.cos(a); st.y[i] = r * Math.sin(a)
            st.r0[i] = r; st.rad[i] = size / 2 + 3
            st.order.push(i)
            out.push({ item: it, s: size })
            edge = Math.max(edge, r + size / 2)
        })
        far = edge
        stars = []      // fresh delegates, registered with the new state
        s = st
        orbits = [0.25, 0.5, 0.75, 1].map(f => f * edge)
        stars = out
        port.bounds = Qt.rect(-edge - 40, -edge - 40, 2 * edge + 80, 2 * edge + 80)
        draw()
        clock.awake = Style.motion && n > 0
    }

    function step(st, dt) {
        const n = st.n, x = st.x, y = st.y, vx = st.vx, vy = st.vy, rad = st.rad
        // Time slows to a stop under the pointer and picks up again after.
        st.time += ((root.hovering > 0 && st.held < 0 ? 0 : 1) - st.time) * Math.min(1, dt * 4)
        const t = st.time
        for (let i = 0; i < n; ++i) {
            if (i === st.held) {
                vx[i] = (st.hx - x[i]) / dt; vy[i] = (st.hy - y[i]) / dt
                x[i] = st.hx; y[i] = st.hy
                continue
            }
            const r = Math.sqrt(x[i] * x[i] + y[i] * y[i]) || 1
            // The flow: tangential speed `speed`, flattening to solid-body
            // rotation inside the core so the middle doesn't whirl.
            const v = Style.motion ? root.speed * Math.min(1, r / 120) * t : 0
            const fx = -y[i] / r * v, fy = x[i] / r * v
            // Drag toward the flow, and a spring back to its own orbit.
            const pull = (st.r0[i] - r) * 1.5
            vx[i] += ((fx - vx[i]) * 1.2 + x[i] / r * pull) * dt
            vy[i] += ((fy - vy[i]) * 1.2 + y[i] / r * pull) * dt
            x[i] += vx[i] * dt; y[i] += vy[i] * dt
        }
        // Covers that overlap push apart (sweep by left edge).
        const order = st.order
        for (let i = 1; i < n; ++i) {
            const v = order[i], key = x[v] - rad[v]
            let j = i - 1
            while (j >= 0 && x[order[j]] - rad[order[j]] > key) { order[j + 1] = order[j]; --j }
            order[j + 1] = v
        }
        for (let a = 0; a < n; ++a) {
            const i = order[a], right = x[i] + rad[i]
            for (let b = a + 1; b < n; ++b) {
                const j = order[b]
                if (x[j] - rad[j] >= right) break
                const dx = x[j] - x[i], dy = y[j] - y[i], rr = rad[i] + rad[j]
                const d2 = dx * dx + dy * dy
                if (d2 >= rr * rr) continue
                const d = Math.sqrt(d2) || 0.01
                const push = (rr - d) / d
                const mi = rad[j] * rad[j] / (rad[i] * rad[i] + rad[j] * rad[j])
                let wi = mi, wj = 1 - mi
                if (i === st.held) { wi = 0; wj = 1 } else if (j === st.held) { wi = 1; wj = 0 }
                x[i] -= dx * push * wi * 0.5; y[i] -= dy * push * wi * 0.5
                x[j] += dx * push * wj * 0.5; y[j] += dy * push * wj * 0.5
                // A soft bounce: they trade some of their approach speed.
                const rel = ((vx[j] - vx[i]) * dx + (vy[j] - vy[i]) * dy) / d
                if (rel < 0) {
                    const kx = dx / d * rel * 0.6, ky = dy / d * rel * 0.6
                    vx[i] += kx * wi; vy[i] += ky * wi
                    vx[j] -= kx * wj; vy[j] -= ky * wj
                }
            }
        }
        if (!Style.motion) {
            // Without motion it doesn't orbit: anything moved settles home.
            let still = true
            for (let i = 0; i < n; ++i) if (Math.abs(vx[i]) + Math.abs(vy[i]) > 2) still = false
            return !still || st.held >= 0
        }
        return t > 0.01 || st.held >= 0 || root.hovering === 0
    }

    function draw() {
        const st = s
        if (!st) return
        for (let i = 0; i < st.n; ++i) {
            const it = st.items[i]
            if (it) { it.x = st.x[i] - it.width / 2; it.y = st.y[i] - it.height / 2 }
        }
    }

    Sim {
        id: clock
        shown: root.visible
        onStep: dt => { awake = root.step(root.s, dt) }
        onDraw: root.draw()
    }

    MapViewport {
        id: port
        anchors.fill: parent

        Repeater {
            model: root.orbits
            delegate: Rectangle {
                required property real modelData
                x: -modelData
                y: -modelData
                width: modelData * 2
                height: modelData * 2
                radius: modelData
                color: "transparent"
                border.width: 1
                border.color: Style.line
            }
        }
        Repeater {
            model: root.stars
            delegate: AlbumDot {
                id: star
                required property var modelData
                required property int index
                Component.onCompleted: root.s.items[index] = star
                width: modelData.s
                height: modelData.s
                z: dragging ? 10 : 0
                onLitChanged: root.hovering += lit ? 1 : -1
                Component.onDestruction: if (lit) root.hovering -= 1
                coverSize: modelData.s > 64 ? 256 : 128
                draggable: true
                albumId: modelData.item.albumId
                title: modelData.item.title
                artist: modelData.item.artist
                detail: qsTr("%n songs", "", modelData.item.tracks)
                        + (modelData.item.plays > 0 ? " · " + qsTr("%n plays", "", modelData.item.plays) : "")
                onOpened: id => root.openAlbum(id)
                onHeld: {
                    const st = root.s
                    st.held = index; st.hx = st.x[index]; st.hy = st.y[index]
                    clock.awake = true
                }
                onPulled: scene => {
                    const p = port.toWorld(scene)
                    root.s.hx = p.x; root.s.hy = p.y
                }
                onDropped: v => {
                    const st = root.s
                    st.held = -1
                    st.vx[index] = v.x / port.world.scale
                    st.vy[index] = v.y / port.world.scale
                    clock.awake = true
                }
            }
        }
    }
    Text {
        anchors.left: parent.left
        anchors.bottom: parent.bottom
        anchors.margins: 20
        textFormat: Text.PlainText
        text: qsTr("Bigger and nearer the middle: more songs and plays")
        color: Style.muted
        font.pixelSize: Style.fontSmall
    }
}
