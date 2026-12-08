import QtQuick
import QtQuick.Controls
import CymtX

// Who is on your music, as a word cloud you can work with. Three ways to
// count: album artists by their songs, everyone credited on a song (the
// "feat." in titles too) by the songs they're on, or artists by plays.
// Click a name: the artists it shares albums with light up, and a panel
// shows its albums with Play, Add to queue and Search. The words fall
// together under gravity and can be thrown; they settle and go still.
Item {
    id: root
    property var items: []
    property bool songs: false        // on the Songs page: one word per credited artist only
    signal searchFor(string text)
    signal openAlbum(string albumId)

    readonly property int maxWords: songs ? 150 : 220
    readonly property int smallest: 14
    readonly property int largest: 72
    property int mode: songs ? 1 : 0  // 0 artists, 1 on the songs, 2 most played
    property var words: []
    property string picked: ""        // the selected name, lower case
    property var near: ({})           // names sharing an album with it
    property var s: null
    onItemsChanged: build()
    onModeChanged: { picked = ""; build() }
    Component.onCompleted: build()
    Keys.onEscapePressed: picked = ""

    TextMetrics { id: metrics; font.weight: Font.Bold }

    // The names for the current way of counting, each with its songs,
    // plays, albums and the names it shares albums with.
    function tally() {
        const by = {}
        const get = name => {
            const k = name.toLowerCase()
            return by[k] || (by[k] = { name: name, key: k, songs: 0, plays: 0, albums: [], with: {} })
        }
        if (songs) {
            // Songs: each song counts once for everyone it credits.
            for (const t of items) {
                const here = []
                for (const name of t.credits || []) {
                    const w = get(name)
                    w.songs += 1; w.plays += t.plays
                    if (!w.seen) w.seen = {}
                    if (!w.seen[t.albumId]) {
                        w.seen[t.albumId] = true
                        w.albums.push({ albumId: t.albumId, title: t.album, artist: t.artist, year: t.year })
                    }
                    here.push(w)
                }
                for (const a of here) for (const b of here) if (a !== b) a.with[b.key] = true
            }
        } else for (const it of items) {
            const here = []
            if (mode === 1) {
                for (const name in it.credits || {}) {
                    const w = get(name), n = it.credits[name]
                    w.songs += n
                    w.plays += it.tracks ? Math.round(it.plays * n / it.tracks) : 0
                    w.albums.push(it)
                    here.push(w)
                }
            } else {
                for (const name of Style.credited(it.artist)) {
                    const w = get(name)
                    w.songs += it.tracks; w.plays += it.plays
                    w.albums.push(it)
                    here.push(w)
                }
            }
            for (const a of here) for (const b of here) if (a !== b) a.with[b.key] = true
        }
        let list = Object.values(by)
        if (mode === 2) list = list.filter(w => w.plays > 0)
        const weight = w => mode === 2 ? w.plays : w.songs
        list.sort((a, b) => weight(b) - weight(a))
        return { list: list.slice(0, maxWords), weight: weight }
    }

    function build() {
        const t = tally(), list = t.list
        const n = list.length
        const st = {
            n: n, x: new Float64Array(n), y: new Float64Array(n), vx: new Float64Array(n), vy: new Float64Array(n),
            hw: new Float64Array(n), hh: new Float64Array(n), m: new Float64Array(n),
            order: [], items: [], held: -1, hx: 0, hy: 0, heat: 1
        }
        if (n) {
            const hi = t.weight(list[0]), lo = t.weight(list[n - 1])
            const ranks = list.map(w => w.plays).sort((a, b) => b - a)
            const hotPlays = Math.max(1, ranks[Math.min(n - 1, Math.floor(n * 0.15))])
            const golden = Math.PI * (3 - Math.sqrt(5))
            list.forEach((w, i) => {
                const f = hi > lo ? Math.sqrt((t.weight(w) - lo) / (hi - lo)) : 1
                w.size = Math.round(smallest + (largest - smallest) * f)
                metrics.font.pixelSize = w.size
                metrics.text = Style.artistName(w.name)
                w.w = metrics.advanceWidth + w.size * 0.5
                w.h = w.size * 1.3
                w.hot = mode !== 2 && w.plays > 0 && w.plays >= hotPlays
                st.hw[i] = w.w / 2; st.hh[i] = w.h / 2; st.m[i] = w.w * w.h
                // Out on a wide ring, the biggest nearest; they fall inward.
                const r = 500 + 240 * Math.sqrt(i), a = i * golden
                st.x[i] = 1.6 * r * Math.cos(a); st.y[i] = r * Math.sin(a)
                st.order.push(i)
            })
        }
        if (!Style.motion) {
            for (let k = 0; k < 700; ++k) step(st, 1 / 60)
            st.heat = 0
        }
        words = []      // fresh delegates, registered with the new state
        s = st
        cloudPort.follow = true
        words = list
        draw()
        clock.awake = Style.motion && n > 0
        if (picked.length && !list.some(w => w.key === picked)) picked = ""
    }

    function pick(word) {
        if (picked === word.key) { picked = ""; return }
        picked = word.key
        near = word.with
    }
    readonly property var pickedWord: {
        for (const w of words) if (w.key === picked) return w
        return null
    }
    // The selected name's songs: every song crediting it, or (counting
    // album artists) every song on their albums.
    function pickedPaths() {
        const w = pickedWord
        if (!w) return []
        if (mode === 1 || songs) return library.pathsCrediting(w.name)
        let out = []
        for (const a of w.albums) out = out.concat(library.albumPaths(a.albumId))
        return out
    }

    // One tick: gravity toward the middle, then pairs that overlap are pushed
    // apart along the shallower axis, the lighter word moving more; found by
    // sweeping words sorted by their left edge, so it stays near O(n log n).
    function step(st, dt) {
        const n = st.n, x = st.x, y = st.y, vx = st.vx, vy = st.vy, hw = st.hw, hh = st.hh, m = st.m
        st.heat = Math.max(st.heat * 0.99, st.held >= 0 ? 0.4 : 0)
        // Gravity eases off as it cools, so the settled cloud isn't squeezed.
        const g = 900 * (0.06 + st.heat)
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
        for (let pass = 0; pass < 5; ++pass)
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
                        // They stop moving into each other along that axis.
                        const rv = vx[i] - vx[j]
                        if (rv * sgn < 0) { vx[i] -= rv * wi; vx[j] += rv * wj }
                    } else {
                        const sgn = y[i] < y[j] ? -1 : 1
                        y[i] += sgn * oy * wi; y[j] -= sgn * oy * wj
                        const rv = vy[i] - vy[j]
                        if (rv * sgn < 0) { vy[i] -= rv * wi; vy[j] += rv * wj }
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
        anchors.rightMargin: panel.visible ? panel.width + 16 : 0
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
                readonly property bool chosen: root.picked === modelData.key
                readonly property bool related: root.picked.length > 0 && root.near[modelData.key] === true
                color: chosen || lit ? Style.accent : related ? Style.accentText
                     : modelData.hot ? Style.accentText : index % 3 === 2 ? Style.muted : Style.text
                // With a name picked, the names it shares nothing with fade back.
                opacity: root.picked.length === 0 || chosen || related || lit ? 1 : 0.28
                Behavior on opacity { NumberAnimation { duration: Style.smooth; easing.type: Easing.OutCubic } }
                activeFocusOnTab: true
                z: drag.active ? 10 : chosen ? 5 : 0
                readonly property bool lit: wordHover.hovered || activeFocus || drag.active
                scale: (lit || chosen) && Style.motion ? 1.08 : 1
                Behavior on scale { NumberAnimation { duration: Style.quick; easing.type: Easing.OutBack } }
                // A line under the picked name.
                Rectangle {
                    visible: word.chosen
                    anchors.horizontalCenter: parent.horizontalCenter
                    anchors.bottom: parent.bottom
                    width: word.contentWidth
                    height: Math.max(2, word.font.pixelSize / 14)
                    color: Style.accent
                }
                ToolTip.visible: lit && !drag.active
                ToolTip.delay: 250
                ToolTip.text: root.statsOf(modelData)
                HoverHandler { id: wordHover; cursorShape: Qt.PointingHandCursor }
                TapHandler { onTapped: root.pick(word.modelData) }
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
                Keys.onReturnPressed: root.pick(modelData)
                Keys.onEnterPressed: root.pick(modelData)
                Accessible.role: Accessible.Button
                Accessible.name: text + ", " + root.statsOf(modelData)
            }
        }
    }

    function statsOf(w) {
        return qsTr("%n albums", "", w.albums.length) + " · " + qsTr("%n songs", "", w.songs)
             + (w.plays > 0 ? " · " + qsTr("%n plays", "", w.plays) : "")
    }

    // How to count, top left.
    Row {
        id: modes
        anchors.left: parent.left
        anchors.top: parent.top
        anchors.margins: 16
        spacing: 2
        Repeater {
            model: root.songs ? [qsTr("Everyone on the songs"), qsTr("Most played")]
                              : [qsTr("Album artists"), qsTr("Everyone on the songs"), qsTr("Most played")]
            delegate: Rectangle {
                id: modeTab
                required property string modelData
                required property int index
                readonly property int value: root.songs ? index + 1 : index
                readonly property bool on: root.mode === value
                width: modeText.implicitWidth + 20
                height: 30
                radius: Style.small
                color: on ? Style.raised : modeHover.hovered || activeFocus ? Style.hover : "transparent"
                border.width: on ? 1 : 0
                border.color: Style.accentText
                activeFocusOnTab: true
                Text {
                    id: modeText
                    anchors.centerIn: parent
                    textFormat: Text.PlainText
                    text: modeTab.modelData
                    color: modeTab.on ? Style.accentText : Style.muted
                    font.pixelSize: Style.fontSmall + 1
                    font.weight: modeTab.on ? Font.DemiBold : Font.Normal
                }
                HoverHandler { id: modeHover; cursorShape: Qt.PointingHandCursor }
                TapHandler { onTapped: root.mode = modeTab.value }
                Keys.onReturnPressed: root.mode = value
                Keys.onSpacePressed: root.mode = value
                Accessible.role: Accessible.RadioButton
                Accessible.name: modelData
                Accessible.checked: on
            }
        }
    }
    Text {
        visible: root.words.length === 0 && root.mode === 2
        anchors.centerIn: parent
        textFormat: Text.PlainText
        text: qsTr("Nothing played yet. Play some music and the names you play most grow here.")
        color: Style.muted
        font.pixelSize: Style.fontBody
    }

    // The picked name: what it has, and what to do with it.
    Rectangle {
        id: panel
        readonly property var w: root.pickedWord
        visible: w !== null
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        anchors.margins: 12
        width: 340
        radius: Style.radius
        color: Style.panel
        border.width: 1
        border.color: Style.line

        Column {
            id: head
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.margins: 18
            spacing: 8
            Item {
                width: parent.width
                height: name.implicitHeight
                Text {
                    id: name
                    anchors.left: parent.left
                    anchors.right: close.left
                    textFormat: Text.PlainText
                    text: panel.w ? Style.artistName(panel.w.name) : ""
                    color: Style.text
                    font.pixelSize: Style.fontTitle
                    font.weight: Font.Bold
                    wrapMode: Text.Wrap
                }
                IconButton {
                    id: close
                    anchors.right: parent.right
                    anchors.top: parent.top
                    glyph: "close"
                    tip: qsTr("Close (Esc)")
                    onClicked: root.picked = ""
                }
            }
            Text {
                width: parent.width
                textFormat: Text.PlainText
                text: panel.w ? root.statsOf(panel.w) : ""
                color: Style.muted
                font.pixelSize: Style.fontBody
                wrapMode: Text.Wrap
            }
            Text {
                width: parent.width
                visible: Object.keys(root.near).length > 0
                textFormat: Text.PlainText
                text: qsTr("Shares albums with %n others, lit in the cloud", "", Object.keys(root.near).length)
                color: Style.accentText
                font.pixelSize: Style.fontSmall + 1
                wrapMode: Text.Wrap
            }
            Flow {
                width: parent.width
                spacing: 8
                AccentButton {
                    text: qsTr("Play")
                    onClicked: { const p = root.pickedPaths(); if (p.length) player.playPaths(p, 0) }
                }
                Button {
                    text: qsTr("Add to queue")
                    flat: true
                    onClicked: { const p = root.pickedPaths(); if (p.length) player.enqueue(p) }
                }
                Button {
                    text: qsTr("Search")
                    flat: true
                    onClicked: { const n = panel.w.name; root.picked = ""; root.searchFor(n) }
                }
            }
        }
        // Their albums, to open.
        GridView {
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: head.bottom
            anchors.bottom: parent.bottom
            anchors.margins: 18
            anchors.topMargin: 14
            clip: true
            cellWidth: Math.floor(width / 4)
            cellHeight: cellWidth
            model: panel.w ? panel.w.albums : []
            ScrollBar.vertical: PixelScrollBar {}
            delegate: Item {
                required property var modelData
                width: GridView.view.cellWidth
                height: GridView.view.cellHeight
                AlbumDot {
                    anchors.fill: parent
                    anchors.margins: 4
                    coverSize: 128
                    albumId: parent.modelData.albumId
                    title: parent.modelData.title
                    artist: parent.modelData.artist
                    detail: parent.modelData.year > 0 ? String(parent.modelData.year) : ""
                    onOpened: id => root.openAlbum(id)
                }
            }
        }
    }
}
