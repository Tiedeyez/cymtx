import QtQuick
import QtQuick.Controls
import CymtX

// The library on a globe you can turn any way. Albums: every cover laid
// flat on the surface, in perspective, placed pole to pole by year, artist
// or plays. Songs: everyone credited on the songs as names floating on the
// sphere, as big as their songs. Drag to spin it in any direction (it keeps
// turning and slows, like a real globe), scroll to zoom, arrow keys turn it.
// Left alone it turns slowly; it holds still under the pointer. Click a
// cover to open it, a name for its panel.
Item {
    id: root
    property var items: []
    property bool songs: false
    signal openAlbum(string albumId)
    signal searchFor(string text)

    readonly property int maxPoints: songs ? 110 : 1500
    property int order: 0                // albums: 0 by year, 1 by artist, 2 by plays
    property var points: []
    property var s: null
    property int hovering: 0
    property real zoom: 1
    property real zoomTo: 1
    property var picked: null           // songs: the name whose panel is open
    readonly property real radius: Math.min(width - (panel.visible ? panel.width + 24 : 0), height) * 0.36 * zoom
    readonly property real cx: (width - (panel.visible ? panel.width + 24 : 0)) / 2
    readonly property real cy: height / 2
    readonly property real eye: radius * 3.2   // how far the eye is from the centre
    onItemsChanged: build()
    onOrderChanged: build()
    onHoveringChanged: wake()
    Component.onCompleted: build()

    TextMetrics { id: metrics; font.weight: Font.Bold }

    // Points spread evenly over the sphere (a Fibonacci lattice), first at
    // the north pole, last at the south, each with its east and south
    // directions so a cover can lie flat on the surface, upright.
    function lattice(n) {
        const out = [], golden = Math.PI * (3 - Math.sqrt(5))
        for (let i = 0; i < n; ++i) {
            const y = n > 1 ? -1 + 2 * (i + 0.5) / n : 0      // screen y: -1 is the top
            const r = Math.sqrt(1 - y * y), a = i * golden
            const p = [r * Math.cos(a), y, r * Math.sin(a)]
            // east = p x up (up = -y), south = p x east
            let e = [p[2], 0, -p[0]]
            const el = Math.hypot(e[0], e[2]) || 1
            e = [e[0] / el, 0, e[2] / el]
            const so = [p[1] * e[2] - p[2] * e[1], p[2] * e[0] - p[0] * e[2], p[0] * e[1] - p[1] * e[0]]
            out.push({ p: p, e: e, s: so })
        }
        return out
    }

    function build() {
        const started = Date.now()
        rebuild_()
        clock.built(Date.now() - started)
    }
    function rebuild_() {
        let list
        if (songs) {
            const by = {}
            for (const t of items)
                for (const name of t.credits || []) {
                    const k = name.toLowerCase()
                    const w = by[k] || (by[k] = { name: name, key: k, songs: 0, plays: 0, albums: [], seen: {} })
                    w.songs += 1; w.plays += t.plays
                    if (!w.seen[t.albumId]) {
                        w.seen[t.albumId] = true
                        w.albums.push({ albumId: t.albumId, title: t.album, artist: t.artist, year: t.year })
                    }
                }
            list = Object.values(by).sort((a, b) => b.songs - a.songs).slice(0, maxPoints)
            const hi = list.length ? list[0].songs : 1, lo = list.length ? list[list.length - 1].songs : 1
            for (const w of list) {
                const f = hi > lo ? Math.sqrt((w.songs - lo) / (hi - lo)) : 1
                w.size = Math.round(13 + 27 * f)
                metrics.font.pixelSize = w.size
                metrics.text = Style.artistName(w.name)
                w.w = metrics.advanceWidth + 8
                w.h = w.size * 1.25
            }
            // Big names spread around the globe, not bunched at a pole.
            const n = list.length, mixed = new Array(n)
            let step = Math.max(1, Math.round(n * 0.618))
            while (n > 1 && gcd(step, n) !== 1) ++step
            for (let i = 0; i < n; ++i) mixed[(i * step) % n] = list[i]
            list = mixed
        } else {
            list = items.slice(0, maxPoints)
            if (order === 0) list.sort((a, b) => (a.year || 9999) - (b.year || 9999) || (a.artist || "").localeCompare(b.artist || ""))
            else if (order === 1) list.sort((a, b) => (a.artist || "").localeCompare(b.artist || "") || a.year - b.year)
            else list.sort((a, b) => b.plays - a.plays || b.tracks - a.tracks)
        }
        const lat = lattice(list.length)
        const pts = list.map((it, i) => ({ item: it, p: lat[i].p, e: lat[i].e, s: lat[i].s }))
        // A cover's side, so neighbours just about touch.
        side = list.length ? Math.max(0.05, Math.min(0.5, Math.sqrt(4 * Math.PI / list.length) * 0.9)) : 0.2
        const old = s
        const st = {
            n: pts.length, items: [],
            R: old ? old.R : [1, 0, 0, 0, 1, 0, 0, 0, 1],           // the globe's turn, row-major 3x3
            w: old ? old.w : [0, 0.15, 0],                           // spin, rad/s about each axis
            held: false
        }
        if (!old) turn(st, [1, 0, 0], -0.35)                          // tipped a little toward you
        points = []      // fresh delegates, registered with the new state
        s = st
        points = pts
        draw()
        wake()
    }
    property real side: 0.2       // cover side, as a fraction of the radius

    function gcd(a, b) { return b ? gcd(b, a % b) : a }

    // Turn the globe by `angle` about `axis` (world axes): R = turn x R.
    function turn(st, axis, angle) {
        const l = Math.hypot(axis[0], axis[1], axis[2])
        if (l < 1e-9 || Math.abs(angle) < 1e-9) return
        const x = axis[0] / l, y = axis[1] / l, z = axis[2] / l
        const c = Math.cos(angle), sn = Math.sin(angle), t = 1 - c
        const m = [t * x * x + c, t * x * y - sn * z, t * x * z + sn * y,
                   t * x * y + sn * z, t * y * y + c, t * y * z - sn * x,
                   t * x * z - sn * y, t * y * z + sn * x, t * z * z + c]
        const R = st.R, o = new Array(9)
        for (let r = 0; r < 3; ++r)
            for (let k = 0; k < 3; ++k)
                o[r * 3 + k] = m[r * 3] * R[k] + m[r * 3 + 1] * R[3 + k] + m[r * 3 + 2] * R[6 + k]
        // Keep it a rotation: re-orthonormalise the rows.
        const a = [o[0], o[1], o[2]], b = [o[3], o[4], o[5]]
        const la = Math.hypot(a[0], a[1], a[2]); a[0] /= la; a[1] /= la; a[2] /= la
        const d = a[0] * b[0] + a[1] * b[1] + a[2] * b[2]
        b[0] -= d * a[0]; b[1] -= d * a[1]; b[2] -= d * a[2]
        const lb = Math.hypot(b[0], b[1], b[2]); b[0] /= lb; b[1] /= lb; b[2] /= lb
        const cc = [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]]
        st.R = [a[0], a[1], a[2], b[0], b[1], b[2], cc[0], cc[1], cc[2]]
    }

    function step(st, dt) {
        // Momentum fades; left alone it drifts back to a slow turn about
        // the vertical axis, and holds still while the pointer is on it.
        const idle = Style.motion && !st.held && hovering === 0 ? 0.15 : 0
        // Under the pointer it stops quickly, so what you aim at stays put.
        const k = Math.min(1, dt * (st.held ? 0 : hovering > 0 ? 6 : 1.1))
        st.w[0] += (0 - st.w[0]) * k
        st.w[1] += (idle - st.w[1]) * k
        st.w[2] += (0 - st.w[2]) * k
        const speed = Math.hypot(st.w[0], st.w[1], st.w[2])
        if (!st.held) turn(st, st.w, speed * dt)
        zoom += (zoomTo - zoom) * Math.min(1, dt * 10)
        return st.held || speed > 0.002 || Math.abs(zoomTo - zoom) > 0.001 || idle > 0
    }

    // Each cover: where its corner, east and south directions land after
    // the turn, made into one perspective matrix. Covers facing away hide.
    function draw() {
        const st = s
        if (!st) return
        const R = st.R, Rad = radius, d = eye, ccx = cx, ccy = cy
        const mul = v => [R[0] * v[0] + R[1] * v[1] + R[2] * v[2],
                          R[3] * v[0] + R[4] * v[1] + R[5] * v[2],
                          R[6] * v[0] + R[7] * v[1] + R[8] * v[2]]
        for (let i = 0; i < st.n; ++i) {
            const it = st.items[i], pt = points[i]
            if (!it || !pt) continue
            const P = mul(pt.p)
            if (songs) {
                // Names stay upright and face you, smaller and fainter behind.
                const w = 1 - P[2] * Rad / d
                it.x = ccx + P[0] * Rad / w - it.width / 2
                it.y = ccy + P[1] * Rad / w - it.height / 2
                it.scale = 1 / w
                it.z = P[2]
                it.depth = P[2]
                continue
            }
            if (P[2] < -0.12) { it.visible = false; continue }
            it.visible = true
            const E = mul(pt.e), S = mul(pt.s)
            const L = side * Rad, h = L / 2
            const sc = L / it.width   // the item is laid out at its own size, scaled to L
            const ex = E[0] * sc, ey = E[1] * sc, ez = E[2] * sc
            const sx = S[0] * sc, sy = S[1] * sc, sz = S[2] * sc
            const tx = P[0] * Rad - E[0] * h - S[0] * h
            const ty = P[1] * Rad - E[1] * h - S[1] * h
            const tz = P[2] * Rad - E[2] * h - S[2] * h
            // Perspective: w = 1 - z/d (nearer is bigger); the centre is
            // added after the divide. The z row is flat: order comes from z.
            const w3 = 1 - tz / d, W0 = -ez / d, W1 = -sz / d
            it.mat = Qt.matrix4x4(ex + ccx * W0, sx + ccx * W1, 0, tx + ccx * w3,
                                  ey + ccy * W0, sy + ccy * W1, 0, ty + ccy * w3,
                                  0, 0, 0, 0,
                                  W0, W1, 0, w3)
            it.z = P[2]
            it.facing = P[2]
        }
    }

    Sim {
        id: clock
        name: "sphere" + (root.songs ? "-songs" : "")
        shown: root.visible
        onStep: dt => { awake = root.step(root.s, dt) }
        onDraw: root.draw()
    }
    function wake() { clock.awake = true }
    onRadiusChanged: if (s) draw()
    onCxChanged: if (s) draw()

    // Spin it: the drag turns it under the pointer, the throw keeps it going.
    DragHandler {
        id: spin
        target: null
        property point last
        cursorShape: active ? Qt.ClosedHandCursor : Qt.OpenHandCursor
        onActiveChanged: {
            const st = root.s
            if (!st) return
            if (active) { last = centroid.position; st.held = true; st.w = [0, 0, 0] }
            else {
                st.held = false
                const v = centroid.velocity
                // Thrown: it keeps the drag's spin (axis and speed together).
                if (Style.motion) st.w = [-v.y / root.radius, v.x / root.radius, 0]
            }
            root.wake()
        }
        onCentroidChanged: if (active) {
            const p = centroid.position, dx = p.x - last.x, dy = p.y - last.y
            last = p
            root.turn(root.s, [-dy, dx, 0], Math.hypot(dx, dy) / root.radius)
            root.draw()
        }
    }
    WheelHandler {
        acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
        onWheel: event => {
            root.zoomTo = Math.max(0.5, Math.min(3, root.zoomTo * Math.pow(1.0015, event.angleDelta.y)))
            root.wake()
        }
    }
    focus: true
    Keys.onPressed: event => {
        const a = 0.18, st = root.s
        if (!st) return
        if (event.key === Qt.Key_Left) root.turn(st, [0, 1, 0], -a)
        else if (event.key === Qt.Key_Right) root.turn(st, [0, 1, 0], a)
        else if (event.key === Qt.Key_Up) root.turn(st, [1, 0, 0], a)
        else if (event.key === Qt.Key_Down) root.turn(st, [1, 0, 0], -a)
        else if (event.key === Qt.Key_Escape && root.picked) { root.picked = null; event.accepted = true; return }
        else return
        event.accepted = true
        root.draw()
        root.wake()
    }

    // A faint disc behind the globe, so its edge reads.
    Rectangle {
        x: root.cx - root.radius * 1.04
        y: root.cy - root.radius * 1.04
        width: root.radius * 2.08
        height: width
        radius: width / 2
        color: Qt.alpha(Style.accent, 0.035)
        border.width: 1
        border.color: Qt.alpha(Style.accent, 0.18)
    }

    Item {
        id: globe
        anchors.fill: parent
        Repeater {
            model: root.points
            delegate: root.songs ? nameDelegate : coverDelegate
        }
    }

    Component {
        id: coverDelegate
        AlbumDot {
            id: tile
            required property var modelData
            required property int index
            Component.onCompleted: root.s.items[index] = tile
            property matrix4x4 mat
            property real facing: 1
            x: 0
            y: 0
            width: 120
            height: 120
            grows: false
            transform: Matrix4x4 { matrix: tile.mat }
            // Darker toward the edge, as if lit from the front.
            opacity: 0.25 + 0.75 * Math.max(0, facing)
            coverSize: root.side * root.radius > 90 ? 256 : 128
            albumId: modelData.item.albumId
            title: modelData.item.title
            artist: modelData.item.artist
            detail: (modelData.item.year > 0 ? modelData.item.year + " · " : "")
                    + qsTr("%n songs", "", modelData.item.tracks)
                    + (modelData.item.plays > 0 ? " · " + qsTr("%n plays", "", modelData.item.plays) : "")
            onLitChanged: root.hovering += lit ? 1 : -1
            Component.onDestruction: if (lit) root.hovering -= 1
            onOpened: id => root.openAlbum(id)
        }
    }
    Component {
        id: nameDelegate
        Text {
            id: name
            required property var modelData
            required property int index
            readonly property var w: modelData.item
            Component.onCompleted: root.s.items[index] = name
            property real depth: 0
            width: name.w.w
            height: name.w.h
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
            textFormat: Text.PlainText
            text: Style.artistName(name.w.name)
            font.pixelSize: name.w.size
            font.weight: Font.Bold
            readonly property bool lit: nameHover.hovered || activeFocus
            readonly property bool chosen: root.picked === name.w
            color: lit || chosen ? Style.accent : depth > 0.3 ? Style.text : Style.muted
            // Names behind the globe all but vanish, so the front reads.
            opacity: lit || chosen ? 1 : depth < 0 ? Math.max(0.04, 0.22 * (1 + depth * 1.6)) : 0.45 + 0.55 * depth
            onLitChanged: root.hovering += lit ? 1 : -1
            Component.onDestruction: if (lit) root.hovering -= 1
            activeFocusOnTab: true
            ToolTip.visible: lit
            ToolTip.delay: 250
            ToolTip.text: qsTr("On %n songs", "", name.w.songs) + (name.w.plays > 0 ? " · " + qsTr("%n plays", "", name.w.plays) : "")
            HoverHandler { id: nameHover; cursorShape: Qt.PointingHandCursor }
            TapHandler { onTapped: root.picked = root.picked === name.w ? null : name.w }
            Keys.onReturnPressed: root.picked = name.w
            Keys.onEnterPressed: root.picked = name.w
            Accessible.role: Accessible.Button
            Accessible.name: text
        }
    }

    // Albums: how to lay them out pole to pole.
    Row {
        anchors.left: parent.left
        anchors.top: parent.top
        anchors.margins: 16
        spacing: 2
        visible: !root.songs
        Repeater {
            model: [qsTr("By year"), qsTr("By artist"), qsTr("By plays")]
            delegate: Rectangle {
                id: orderTab
                required property string modelData
                required property int index
                readonly property bool on: root.order === index
                width: orderText.implicitWidth + 20
                height: 30
                radius: Style.small
                color: on ? Style.raised : orderHover.hovered || activeFocus ? Style.hover : "transparent"
                border.width: on ? 1 : 0
                border.color: Style.accentText
                activeFocusOnTab: true
                Text {
                    id: orderText
                    anchors.centerIn: parent
                    textFormat: Text.PlainText
                    text: orderTab.modelData
                    color: orderTab.on ? Style.accentText : Style.muted
                    font.pixelSize: Style.fontSmall + 1
                    font.weight: orderTab.on ? Font.DemiBold : Font.Normal
                }
                HoverHandler { id: orderHover; cursorShape: Qt.PointingHandCursor }
                TapHandler { onTapped: root.order = orderTab.index }
                Keys.onReturnPressed: root.order = index
                Keys.onSpacePressed: root.order = index
                Accessible.role: Accessible.RadioButton
                Accessible.name: modelData
                Accessible.checked: on
            }
        }
    }
    Text {
        anchors.left: parent.left
        anchors.bottom: parent.bottom
        anchors.margins: 20
        textFormat: Text.PlainText
        text: root.songs ? qsTr("Drag to spin, scroll to zoom. Bigger: on more songs.")
            : root.order === 0 ? qsTr("Drag to spin, scroll to zoom. Oldest at the top, newest at the bottom.")
            : root.order === 1 ? qsTr("Drag to spin, scroll to zoom. A to Z from top to bottom.")
            : qsTr("Drag to spin, scroll to zoom. Most played at the top.")
        color: Style.muted
        font.pixelSize: Style.fontSmall
    }

    ArtistPanel {
        id: panel
        w: root.songs ? root.picked : null
        bySongs: true
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        anchors.margins: 12
        onClosed: root.picked = null
        onOpenAlbum: id => root.openAlbum(id)
        onSearchFor: t => root.searchFor(t)
    }
}
