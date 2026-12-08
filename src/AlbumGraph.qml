import QtQuick
import QtQuick.Controls
import CymtX

// The library as a living graph. Each artist is a hub; its albums hang
// around it on springs; a line links two artists credited together. Hubs
// collide, links pull, and a soft gravity holds it together until it
// settles and sleeps. Drag a hub and its albums trail behind it; drag an
// album and it tugs its hub, then springs home. Click a hub to search for
// that artist, a cover to open it.
Item {
    id: root
    property var items: []
    // On the Songs page: items are songs, hubs are everyone credited on
    // them, sized by their songs, linked when they share a song; no covers.
    property bool songs: false
    signal openAlbum(string albumId)
    signal searchFor(string text)

    readonly property int node: 44
    readonly property int maxAlbums: 800
    readonly property int maxHubs: 160
    property var hubs: []      // {name, r, R, count, songs}
    property var nodes: []     // {item, hub}
    property var links: []     // {a, b, w, n}
    property var spokes: []    // one per node
    property int hot: -1       // the hub under the pointer
    // Physics, in plain arrays so a tick touches no QML property.
    property var s: null
    onItemsChanged: build()
    Component.onCompleted: build()

    function build() {
        const started = Date.now()
        rebuild_()
        clock.built(Date.now() - started)
    }
    function rebuild_() {
        // An album hangs off its first-billed artist; the others it credits
        // get a hub of their own, linked to it.
        const byArtist = {}, order = [], credits = []
        const hubOf = k => { if (!(k in byArtist)) { byArtist[k] = []; order.push(k) } return k }
        let groups
        if (songs) {
            const by = {}
            for (const t of items) {
                const names = t.credits || []
                for (const n of names) {
                    const k = n.toLowerCase()
                    ;(by[k] || (by[k] = { name: n, albums: [], size: 0, plays: 0 })).size++
                    by[k].plays += t.plays
                }
                for (let i = 0; i < names.length; ++i)
                    for (let j = i + 1; j < names.length; ++j)
                        credits.push([by[names[i].toLowerCase()].name, by[names[j].toLowerCase()].name])
            }
            groups = Object.values(by).sort((a, b) => b.size - a.size).slice(0, maxHubs)
        } else {
            for (const it of items.slice(0, maxAlbums)) {
                const names = Style.credited(it.artist)
                byArtist[hubOf(names[0])].push(it)
                for (const other of names.slice(1)) { hubOf(other); credits.push([names[0], other]) }
            }
            groups = order.map(k => ({ name: k, albums: byArtist[k] }))
            groups.sort((a, b) => b.albums.length - a.albums.length)
            groups = groups.slice(0, maxHubs)
        }

        // Each hub's albums sit on rings around it: these are their homes.
        const step = node + 10
        const home = []
        for (const g of groups) {
            g.r = songs ? 16 + 3.2 * Math.sqrt(g.size) : 20 + 5 * Math.sqrt(g.albums.length)
            let ring = g.r + 16 + node / 2, left = g.albums.length, first = true
            while (left > 0) {
                const n = Math.min(Math.max(1, Math.floor(2 * Math.PI * ring / step)), left)
                for (let i = 0; i < n; ++i) {
                    const a = 2 * Math.PI * i / n - Math.PI / 2 + (first ? 0 : 0.35)
                    home.push([ring * Math.cos(a), ring * Math.sin(a)])
                }
                left -= n
                first = false
                if (left > 0) ring += step
            }
            g.R = g.albums.length ? ring + node / 2 + 26 : g.r + 30
        }

        const index = {}
        groups.forEach((g, gi) => index[g.name] = gi)
        const weight = {}
        const bump = (i, j) => {
            if (i === j) return
            const k = Math.min(i, j) + "|" + Math.max(i, j)
            weight[k] = (weight[k] || 0) + 1
        }
        for (const [a, b] of credits)
            if (a in index && b in index) bump(index[a], index[b])
        // Who appears on whose songs: a song credit naming another hub.
        const byLower = {}
        groups.forEach((g, gi) => byLower[g.name.toLowerCase()] = gi)
        if (!songs) groups.forEach((g, gi) => {
            for (const a of g.albums)
                for (const name in a.credits || {}) {
                    const hi = byLower[name.toLowerCase()]
                    if (hi !== undefined) bump(gi, hi)
                }
        })
        let most = 1
        for (const k in weight) most = Math.max(most, weight[k])
        const l = []
        for (const k in weight) {
            const [i, j] = k.split("|").map(Number)
            l.push({ a: i, b: j, w: weight[k] / most, n: weight[k] })
        }

        const H = groups.length, N = home.length
        const st = {
            H: H, N: N,
            R: new Float64Array(H), hx: new Float64Array(H), hy: new Float64Array(H),
            hvx: new Float64Array(H), hvy: new Float64Array(H), deg: new Float64Array(H),
            held: -1, fx: 0, fy: 0,                 // a hub being dragged
            hub: new Int32Array(N), dx: new Float64Array(N), dy: new Float64Array(N),
            px: new Float64Array(N), py: new Float64Array(N),
            vx: new Float64Array(N), vy: new Float64Array(N),
            grab: -1, gx: 0, gy: 0, gvx: 0, gvy: 0, // an album being dragged
            la: new Int32Array(l.length), lb: new Int32Array(l.length),
            alpha: 1, target: 0, moving: true,
            hubItems: [], nodeItems: [], linkItems: [], spokeItems: []
        }
        const golden = Math.PI * (3 - Math.sqrt(5))
        const h = [], n = []
        let k = 0
        groups.forEach((g, gi) => {
            st.R[gi] = g.R
            // Start packed tight near the middle; collisions spread them out.
            const rr = 24 * Math.sqrt(gi), a = gi * golden
            st.hx[gi] = rr * Math.cos(a); st.hy[gi] = rr * Math.sin(a)
            h.push({ name: g.name, r: g.r, R: g.R, count: songs ? g.size : g.albums.length,
                     songs: songs ? g.size : g.albums.reduce((sum, a) => sum + a.tracks, 0) })
            for (const a of g.albums) {
                st.hub[k] = gi
                st.dx[k] = home[k][0]; st.dy[k] = home[k][1]
                st.px[k] = st.hx[gi]; st.py[k] = st.hy[gi]
                n.push({ item: a, hub: gi })
                ++k
            }
        })
        l.forEach((e, i) => { st.la[i] = e.a; st.lb[i] = e.b; st.deg[e.a]++; st.deg[e.b]++ })

        if (!Style.motion) {
            // No motion: work the layout out at once and show it at rest.
            for (let t = 0; t < 400 && st.alpha > 0.002; ++t) stepHubs(st)
            for (let i = 0; i < N; ++i) {
                st.px[i] = st.hx[st.hub[i]] + st.dx[i]; st.py[i] = st.hy[st.hub[i]] + st.dy[i]
            }
            st.moving = false
        }
        // Empty the models first: every delegate is made anew and registers
        // with the new state (a Repeater given an equal array keeps its old ones).
        hubs = []; links = []; nodes = []; spokes = []
        s = st
        port.follow = true
        hubs = h; links = l; nodes = n; spokes = n
        draw()
        clock.awake = Style.motion
    }

    // One tick of the hubs, in the manner of d3-force: gravity to the middle
    // (wider than tall), springs along links, collisions, then velocity
    // decay. `alpha` cools toward `target`; dragging keeps it warm.
    function stepHubs(st) {
        st.alpha += (st.target - st.alpha) * 0.0228
        const a = st.alpha, H = st.H, R = st.R, x = st.hx, y = st.hy, vx = st.hvx, vy = st.hvy
        for (let i = 0; i < H; ++i) { vx[i] -= x[i] * 0.035 * a; vy[i] -= y[i] * 0.06 * a }
        for (let e = 0; e < st.la.length; ++e) {
            const i = st.la[e], j = st.lb[e]
            let dx = x[j] + vx[j] - x[i] - vx[i], dy = y[j] + vy[j] - y[i] - vy[i]
            const d = Math.sqrt(dx * dx + dy * dy) || 1
            const f = (d - (R[i] + R[j] + 60)) / d * a * 0.6 / Math.min(st.deg[i], st.deg[j])
            const bias = st.deg[i] / (st.deg[i] + st.deg[j])
            dx *= f; dy *= f
            vx[j] -= dx * bias; vy[j] -= dy * bias
            vx[i] += dx * (1 - bias); vy[i] += dy * (1 - bias)
        }
        for (let pass = 0; pass < 2; ++pass)
            for (let i = 0; i < H; ++i)
                for (let j = i + 1; j < H; ++j) {
                    const rr = R[i] + R[j] + 24
                    let dx = x[i] + vx[i] - x[j] - vx[j], dy = y[i] + vy[i] - y[j] - vy[j]
                    const d2 = dx * dx + dy * dy
                    if (d2 >= rr * rr) continue
                    let d = Math.sqrt(d2)
                    if (d < 1e-3) { dx = (i - j) * 0.01 + 0.01; dy = 0.01; d = Math.abs(dx) + 0.01 }
                    const f = (rr - d) / d * 0.7, m = R[j] * R[j] / (R[i] * R[i] + R[j] * R[j])
                    vx[i] += dx * f * m; vy[i] += dy * f * m
                    vx[j] -= dx * f * (1 - m); vy[j] -= dy * f * (1 - m)
                }
        // An album held away from home tugs its hub along.
        if (st.grab >= 0) {
            const g = st.grab, hb = st.hub[g]
            vx[hb] += (st.gx - x[hb] - st.dx[g]) * 0.01
            vy[hb] += (st.gy - y[hb] - st.dy[g]) * 0.01
        }
        for (let i = 0; i < H; ++i) {
            if (i === st.held) { vx[i] = (st.fx - x[i]) * 0.5; vy[i] = (st.fy - y[i]) * 0.5; x[i] = st.fx; y[i] = st.fy; continue }
            vx[i] *= 0.6; vy[i] *= 0.6
            x[i] += vx[i]; y[i] += vy[i]
        }
    }

    // Albums are masses on springs to their homes around the hub: a little
    // underdamped, so they sway as the hub moves and settle.
    function stepAlbums(st, dt) {
        const k = 160, c = 10
        let moving = false
        for (let i = 0; i < st.N; ++i) {
            if (i === st.grab) {
                st.vx[i] = st.gvx; st.vy[i] = st.gvy
                st.px[i] = st.gx; st.py[i] = st.gy
                moving = true
                continue
            }
            const tx = st.hx[st.hub[i]] + st.dx[i], ty = st.hy[st.hub[i]] + st.dy[i]
            st.vx[i] += (k * (tx - st.px[i]) - c * st.vx[i]) * dt
            st.vy[i] += (k * (ty - st.py[i]) - c * st.vy[i]) * dt
            st.px[i] += st.vx[i] * dt
            st.py[i] += st.vy[i] * dt
            if (!moving && (Math.abs(tx - st.px[i]) > 0.3 || Math.abs(ty - st.py[i]) > 0.3
                            || Math.abs(st.vx[i]) + Math.abs(st.vy[i]) > 3))
                moving = true
        }
        st.moving = moving
    }

    function line(it, x1, y1, x2, y2) {
        if (!it) return
        const dx = x2 - x1, dy = y2 - y1
        it.x = x1
        it.y = y1 - it.height / 2
        it.width = Math.sqrt(dx * dx + dy * dy)
        it.rotation = Math.atan2(dy, dx) * 57.29578
    }

    function draw() {
        const st = s
        if (!st) return
        let x0 = Infinity, y0 = Infinity, x1 = -Infinity, y1 = -Infinity
        for (let i = 0; i < st.H; ++i) {
            const it = st.hubItems[i]
            if (it) { it.x = st.hx[i] - it.width / 2; it.y = st.hy[i] - it.height / 2 }
            x0 = Math.min(x0, st.hx[i] - st.R[i]); x1 = Math.max(x1, st.hx[i] + st.R[i])
            y0 = Math.min(y0, st.hy[i] - st.R[i]); y1 = Math.max(y1, st.hy[i] + st.R[i])
        }
        for (let i = 0; i < st.N; ++i) {
            const it = st.nodeItems[i]
            if (it) { it.x = st.px[i] - it.width / 2; it.y = st.py[i] - it.height / 2 }
            line(st.spokeItems[i], st.hx[st.hub[i]], st.hy[st.hub[i]], st.px[i], st.py[i])
        }
        for (let e = 0; e < st.la.length; ++e)
            line(st.linkItems[e], st.hx[st.la[e]], st.hy[st.la[e]], st.hx[st.lb[e]], st.hy[st.lb[e]])
        if (st.H && port.follow)
            port.bounds = Qt.rect(x0, y0, x1 - x0, y1 - y0)
    }

    Sim {
        id: clock
        name: "graph" + (root.songs ? "-songs" : "")
        shown: root.visible
        onStep: dt => {
            const st = root.s
            if (st.alpha > 0.002 || st.target > 0) root.stepHubs(st)
            root.stepAlbums(st, dt)
            awake = st.alpha > 0.002 || st.target > 0 || st.moving
        }
        onDraw: root.draw()
    }
    function wake() { if (s) { s.alpha = Math.max(s.alpha, 0.3); clock.awake = true } }

    component Line: Rectangle {
        antialiasing: true
        transformOrigin: Item.Left
    }

    MapViewport {
        id: port
        anchors.fill: parent

        Repeater {
            model: root.links
            delegate: Line {
                required property var modelData
                required property int index
                Component.onCompleted: root.s.linkItems[index] = this
                height: 1.5 + 4 * modelData.w
                color: Style.accent
                opacity: root.hot < 0 ? 0.3 + 0.5 * modelData.w
                       : root.hot === modelData.a || root.hot === modelData.b ? 1 : 0.08
                Behavior on opacity { NumberAnimation { duration: Style.quick } }
            }
        }
        Repeater {
            model: root.spokes
            delegate: Line {
                required property var modelData
                required property int index
                Component.onCompleted: root.s.spokeItems[index] = this
                height: 1
                color: root.hot === modelData.hub ? Style.muted : Style.line
            }
        }
        Repeater {
            model: root.hubs
            delegate: Item {
                id: hub
                required property var modelData
                required property int index
                Component.onCompleted: root.s.hubItems[index] = hub
                width: modelData.r * 2
                height: modelData.r * 2
                z: 2
                activeFocusOnTab: true
                readonly property bool lit: hubHover.hovered || activeFocus || hubDrag.active
                onLitChanged: root.hot = lit ? index : (root.hot === index ? -1 : root.hot)
                scale: hubDrag.active && Style.motion ? 1.15 : 1
                Behavior on scale { NumberAnimation { duration: Style.quick; easing.type: Easing.OutBack } }
                Rectangle {
                    anchors.fill: parent
                    radius: width / 2
                    color: hub.lit ? Style.accentFill : Style.raised
                    border.width: 2
                    border.color: hub.lit ? Style.accent : Style.accentText
                    Text {
                        anchors.centerIn: parent
                        textFormat: Text.PlainText
                        text: hub.modelData.count > 0 ? hub.modelData.count : ""
                        color: hub.lit ? Style.accentInk : Style.text
                        font.pixelSize: Math.max(Style.fontSmall, hub.modelData.r * 0.7)
                        font.weight: Font.Bold
                    }
                }
                Text {
                    textFormat: Text.PlainText
                    anchors.horizontalCenter: parent.horizontalCenter
                    // Under the outermost ring, so albums never cover it.
                    y: hub.modelData.R - 26 + hub.modelData.r + 2
                    text: Style.artistName(hub.modelData.name)
                    color: hub.lit ? Style.accentText : Style.text
                    font.pixelSize: 22
                    font.weight: Font.DemiBold
                }
                ToolTip.visible: lit && !hubDrag.active
                ToolTip.delay: 250
                ToolTip.text: Style.artistName(modelData.name) + "\n"
                              + (root.songs ? qsTr("On %n songs", "", modelData.songs)
                                            : qsTr("%n albums", "", modelData.count) + " · " + qsTr("%n songs", "", modelData.songs))
                              + "\n" + qsTr("Click to search for them")
                HoverHandler { id: hubHover; cursorShape: Qt.PointingHandCursor }
                TapHandler { onTapped: root.searchFor(hub.modelData.name) }
                DragHandler {
                    id: hubDrag
                    target: null
                    cursorShape: Qt.ClosedHandCursor
                    onActiveChanged: {
                        const st = root.s
                        if (active) {
                            const p = port.toWorld(centroid.scenePosition)
                            st.held = hub.index; st.fx = p.x; st.fy = p.y
                            st.target = 0.3
                            port.letGo()          // the view holds still under your hand
                            root.wake()
                        } else {
                            st.held = -1
                            st.target = 0
                            // Thrown: it carries the pointer's speed (per tick).
                            st.hvx[hub.index] = centroid.velocity.x / port.world.scale / 60 * 0.6
                            st.hvy[hub.index] = centroid.velocity.y / port.world.scale / 60 * 0.6
                        }
                    }
                    onCentroidChanged: if (active) {
                        const p = port.toWorld(centroid.scenePosition)
                        root.s.fx = p.x; root.s.fy = p.y
                    }
                }
                Keys.onReturnPressed: root.searchFor(modelData.name)
                Keys.onEnterPressed: root.searchFor(modelData.name)
                Accessible.role: Accessible.Button
                Accessible.name: Style.artistName(modelData.name) + ", " + qsTr("%n albums", "", modelData.count)
            }
        }
        Repeater {
            model: root.nodes
            delegate: AlbumDot {
                id: album
                required property var modelData
                required property int index
                Component.onCompleted: root.s.nodeItems[index] = album
                width: root.node
                height: root.node
                z: dragging ? 20 : 1
                coverSize: 96
                draggable: true
                albumId: modelData.item.albumId
                title: modelData.item.title
                artist: modelData.item.artist
                detail: modelData.item.year > 0 ? String(modelData.item.year) : ""
                onOpened: id => root.openAlbum(id)
                onHeld: {
                    const st = root.s
                    st.grab = index; st.gx = st.px[index]; st.gy = st.py[index]; st.gvx = st.gvy = 0
                    st.target = 0.15
                    port.letGo()
                    root.wake()
                }
                onPulled: scene => {
                    const st = root.s, p = port.toWorld(scene)
                    st.gx = p.x; st.gy = p.y
                }
                onDropped: v => {
                    const st = root.s
                    st.grab = -1
                    st.target = 0
                    // Let go with the throw's speed; the spring brings it home.
                    st.vx[index] = v.x / port.world.scale
                    st.vy[index] = v.y / port.world.scale
                    root.wake()
                }
            }
        }
    }
}
