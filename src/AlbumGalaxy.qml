import QtQuick
import QtQuick.Controls
import CymtX

// Your listening, as a galaxy. What's playing sits in the core; around it,
// rings by when you last played an album: today, this week, this month,
// earlier, and out on the rim everything you've never played. Bigger means
// played more; along each ring an artist's albums sit together. Albums
// orbit (inner rings turn faster), bump apart, and can be thrown; when you
// play one it falls inward to the core. Rediscover plays something from
// the rim. The galaxy eases to a stop while the pointer is on a cover.
// On the Songs page the same, song by song: a click plays the song.
Item {
    id: root
    property var items: []
    property bool songs: false
    function idOf(it) { return songs ? it.path : it.albumId }
    readonly property string coreId: songs ? player.currentPath : player.albumId
    signal openAlbum(string albumId)

    readonly property int maxAlbums: 1500
    readonly property real speed: 20       // orbital speed, px/s
    readonly property var bandNames: [qsTr("Now playing"), qsTr("Today"), qsTr("This week"),
                                      qsTr("This month"), qsTr("Earlier"), qsTr("Never played")]
    property var stars: []
    property var rings: []                 // {r, label, count, inner}
    property var s: ({ n: 0, items: [], byId: {} })
    property int hovering: 0
    onHoveringChanged: if (hovering === 0 && Style.motion) clock.awake = true
    onItemsChanged: build()
    Component.onCompleted: build()
    Connections {
        target: player
        function onCurrentChanged() { if (root.s.coreId !== root.coreId) root.build() }
    }

    function bandOf(it, now) {
        if (idOf(it) === coreId) return 0
        if (!it.lastPlayed) return 5
        const age = now - it.lastPlayed
        return age < 86400 ? 1 : age < 7 * 86400 ? 2 : age < 30 * 86400 ? 3 : 4
    }

    function build() {
        const now = Date.now() / 1000
        // Songs: everything played, then as many of the rest as fit.
        const list = songs ? items.filter(it => it.lastPlayed > 0 || idOf(it) === coreId)
                                  .concat(items.filter(it => !it.lastPlayed && idOf(it) !== coreId)).slice(0, maxAlbums)
                           : items.slice(0, maxAlbums)
        const bands = [[], [], [], [], [], []]
        for (const it of list) bands[bandOf(it, now)].push(it)
        const most = Math.max(1, ...list.map(it => it.plays))
        const sizeOf = songs ? (it, b) => b === 0 ? 112 : b === 5 ? 22 : 28 + 40 * Math.sqrt(it.plays / most)
                             : (it, b) => b === 0 ? 132 : b === 5 ? 34 : 38 + 52 * Math.sqrt(it.plays / most)

        // Each band is a few lanes wide, its albums in artist order along
        // the lanes so an artist's albums sit together.
        const out = [], ringList = []
        let r = 0
        bands.forEach((band, b) => {
            if (!band.length) return
            if (b === 0) {
                out.push({ item: band[0], s: sizeOf(band[0], 0), r: 0, a: 0, band: 0 })
                r = 66 + 40
                ringList.push({ r: 0, label: bandNames[0], count: 1, band: 0 })
                return
            }
            band.sort((x, y) => (x.artist || "").localeCompare(y.artist || "") || x.title.localeCompare(y.title))
            const big = Math.max(...band.map(it => sizeOf(it, b)))
            const step = big + 12
            const inner = r + 30
            let lane = inner + step / 2, left = band.length, k = 0
            while (left > 0) {
                const fit = Math.max(6, Math.floor(2 * Math.PI * lane / step))
                const n = Math.min(fit, left)
                for (let i = 0; i < n; ++i, ++k) {
                    const it = band[k]
                    out.push({ item: it, s: sizeOf(it, b), r: lane, a: 2 * Math.PI * (i / n) + lane * 0.01, band: b })
                }
                left -= n
                if (left > 0) lane += step
            }
            // The rim may hold only some of the songs; its label counts them all.
            const total = songs && b === 5 ? items.filter(it => !it.lastPlayed).length : band.length
            ringList.push({ r: inner, label: bandNames[b], count: total, band: b })
            r = lane + step / 2
        })
        const edge = r + 20

        // Carry each album's motion over, so after a play it travels to its
        // new ring instead of jumping; on first sight they fall in from far.
        const old = s.byId, first = s.n === 0
        const n = out.length
        const st = {
            n: n, items: [], byId: {}, ids: out.map(o => idOf(o.item)), coreId: coreId,
            held: -1, hx: 0, hy: 0, time: 1,
            x: new Float64Array(n), y: new Float64Array(n), vx: new Float64Array(n), vy: new Float64Array(n),
            r0: new Float64Array(n), rad: new Float64Array(n), order: []
        }
        out.forEach((o, i) => {
            st.r0[i] = o.r
            st.rad[i] = o.s / 2 + 3
            st.order.push(i)
            const was = old[idOf(o.item)]
            if (was && !first) {
                st.x[i] = was.x; st.y[i] = was.y; st.vx[i] = was.vx; st.vy[i] = was.vy
            } else {
                const far = Style.motion ? 1.7 : 1
                st.x[i] = o.r * far * Math.cos(o.a); st.y[i] = o.r * far * Math.sin(o.a)
            }
        })
        stars = []      // fresh delegates, registered with the new state
        s = st
        rings = ringList
        stars = out
        port.bounds = Qt.rect(-edge, -edge, 2 * edge, 2 * edge)
        draw()
        clock.awake = n > 0
    }

    // Play something from the farthest ring that has anything: never played
    // first, then the longest ago.
    function rediscover() {
        const now = Date.now() / 1000
        for (const b of [5, 4, 3]) {
            const pool = items.filter(it => bandOf(it, now) === b)
            if (!pool.length) continue
            if (songs) {
                // Twenty-five of them, in a random order.
                const pick = pool.slice()
                for (let i = pick.length - 1; i > 0; --i) {
                    const j = Math.floor(Math.random() * (i + 1)); const t = pick[i]; pick[i] = pick[j]; pick[j] = t
                }
                player.playPaths(pick.slice(0, 25).map(it => it.path), 0)
            } else {
                player.playAlbum(pool[Math.floor(Math.random() * pool.length)].albumId, 0)
            }
            return
        }
    }

    function step(st, dt) {
        const n = st.n, x = st.x, y = st.y, vx = st.vx, vy = st.vy, rad = st.rad
        // Time slows to a stop on a cover and picks up again after.
        st.time += ((root.hovering > 0 && st.held < 0 ? 0 : 1) - st.time) * Math.min(1, dt * 4)
        const t = Style.motion ? st.time : 0
        let fast = 0
        for (let i = 0; i < n; ++i) {
            if (i === st.held) {
                vx[i] = (st.hx - x[i]) / dt; vy[i] = (st.hy - y[i]) / dt
                x[i] = st.hx; y[i] = st.hy
                continue
            }
            const r = Math.sqrt(x[i] * x[i] + y[i] * y[i]) || 1
            // The flow: tangential speed `speed`, solid-body inside the core.
            const v = st.r0[i] > 0 ? root.speed * Math.min(1, r / 140) * t : 0
            const fx = -y[i] / r * v, fy = x[i] / r * v
            // Drag toward the flow, and a spring back to its own ring.
            const pull = (st.r0[i] - r) * 2.2
            vx[i] += ((fx - vx[i]) * 1.6 + x[i] / r * pull) * dt
            vy[i] += ((fy - vy[i]) * 1.6 + y[i] / r * pull) * dt
            x[i] += vx[i] * dt; y[i] += vy[i] * dt
            fast = Math.max(fast, Math.abs(vx[i] - fx) + Math.abs(vy[i] - fy) + Math.abs(st.r0[i] - r))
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
                const rel = ((vx[j] - vx[i]) * dx + (vy[j] - vy[i]) * dy) / d
                if (rel < 0) {
                    const kx = dx / d * rel * 0.6, ky = dy / d * rel * 0.6
                    vx[i] += kx * wi; vy[i] += ky * wi
                    vx[j] -= kx * wj; vy[j] -= ky * wj
                }
            }
        }
        // Orbiting never ends while shown; without motion it stops once
        // everything is home.
        if (Style.motion) return t > 0.01 || st.held >= 0 || root.hovering === 0
        return fast > 1 || st.held >= 0
    }

    function draw() {
        const st = s
        const keep = {}
        for (let i = 0; i < st.n; ++i) {
            const it = st.items[i]
            if (it) { it.x = st.x[i] - it.width / 2; it.y = st.y[i] - it.height / 2 }
            keep[st.ids[i]] = { x: st.x[i], y: st.y[i], vx: st.vx[i], vy: st.vy[i] }
        }
        st.byId = keep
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

        // The rings, under the covers.
        Repeater {
            model: root.rings
            delegate: Rectangle {
                required property var modelData
                visible: modelData.band > 0
                x: -modelData.r
                y: -modelData.r
                width: modelData.r * 2
                height: modelData.r * 2
                radius: modelData.r
                color: "transparent"
                border.width: 2
                border.color: modelData.band === 5 ? Style.line : Qt.alpha(Style.accent, 0.35)
            }
        }
        // Each ring named on its top edge with how many it holds, over the covers.
        Repeater {
            model: root.rings
            delegate: Rectangle {
                id: tag
                required property var modelData
                z: 30
                x: -width / 2
                y: modelData.band > 0 ? -modelData.r - height / 2 : -96
                width: label.implicitWidth + 18
                height: label.implicitHeight + 8
                radius: height / 2
                color: Style.window
                border.width: 1
                border.color: modelData.band === 5 ? Style.line : Style.accentText
                Text {
                    id: label
                    anchors.centerIn: parent
                    textFormat: Text.PlainText
                    text: tag.modelData.band === 0 ? tag.modelData.label
                          : tag.modelData.label + "  " + tag.modelData.count
                    color: tag.modelData.band === 5 ? Style.muted : Style.accentText
                    font.pixelSize: 18
                    font.weight: Font.DemiBold
                }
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
                z: dragging ? 10 : modelData.band === 0 ? 5 : 1
                opacity: modelData.band === 5 && !lit ? 0.75 : 1
                onLitChanged: root.hovering += lit ? 1 : -1
                Component.onDestruction: if (lit) root.hovering -= 1
                coverSize: modelData.s > 64 ? 256 : 128
                draggable: true
                albumId: modelData.item.albumId
                title: modelData.item.title
                artist: modelData.item.artist
                detail: (root.songs ? modelData.item.album + "\n" : "") + root.lastText(modelData.item)
                onOpened: id => root.songs ? player.playPaths([modelData.item.path], 0) : root.openAlbum(id)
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

    function lastText(it) {
        const plays = it.plays > 0 ? qsTr("%n plays", "", it.plays) : qsTr("Never played")
        if (!it.lastPlayed) return plays
        const age = Date.now() / 1000 - it.lastPlayed
        const when = age < 3600 ? qsTr("%n minutes ago", "", Math.max(1, Math.round(age / 60)))
                   : age < 86400 ? qsTr("%n hours ago", "", Math.round(age / 3600))
                   : qsTr("%n days ago", "", Math.round(age / 86400))
        return plays + " · " + qsTr("last %1").arg(when)
    }

    Column {
        anchors.left: parent.left
        anchors.bottom: parent.bottom
        anchors.margins: 20
        spacing: 10
        AccentButton {
            text: qsTr("Rediscover")
            visible: root.items.length > 0
            onClicked: root.rediscover()
            ToolTip.visible: hovered
            ToolTip.delay: 400
            ToolTip.text: root.songs ? qsTr("Play 25 songs from the outermost ring: never played, or not for the longest")
                                     : qsTr("Play an album from the outermost ring: never played, or not for the longest")
        }
        Text {
            textFormat: Text.PlainText
            text: qsTr("Rings: when you last played it. Bigger: played more.")
            color: Style.muted
            font.pixelSize: Style.fontSmall
        }
    }
}
