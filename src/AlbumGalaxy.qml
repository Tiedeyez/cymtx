import QtQuick
import QtQuick.Controls
import CymtX

// Your listening, as a galaxy. What's playing sits in the core; around it,
// rings by when you last played it: today, this week, this month, earlier,
// and out on the rim everything you've never played. Bigger means played
// more; along each ring an artist's music sits together. Every lane of a
// ring turns at its own speed, inner ones faster (a flat rotation curve,
// as real galaxies have), so the lanes slide past one another. Rediscover
// plays something from the rim. It eases to a stop under the pointer.
//
// Built to stay fast with thousands of songs: each lane is one item that
// turns, its covers are plain images, and the pointer finds the cover under
// it by arithmetic (radius picks the lane, angle the cover), so a frame
// costs one rotation per lane whatever the count.
Item {
    id: root
    property var items: []
    property bool songs: false
    signal openAlbum(string albumId)

    readonly property int maxStars: songs ? 3000 : 1500
    readonly property real speed: 20       // orbital speed, px/s
    readonly property var bandNames: [qsTr("Now playing"), qsTr("Today"), qsTr("This week"),
                                      qsTr("This month"), qsTr("Earlier"), qsTr("Never played")]
    function idOf(it) { return songs ? it.path : it.albumId }
    readonly property string coreId: songs ? player.currentPath : player.albumId

    property var lanes: []                 // {r, band, stars: [{item, a, s}]}
    property var rings: []                 // {r, label, count, band}
    property var laneItems: []
    property var rot: []                   // each lane's turn, radians
    property real time: 1                  // eases to 0 under the pointer
    property var hot: null                 // {lane, k} under the pointer
    property var chosen: null              // {lane, k} picked with the keys
    readonly property var shownStar: hot || chosen
    onItemsChanged: build()
    Component.onCompleted: build()
    Connections {
        target: player
        function onCurrentChanged() { if (root.builtCore !== root.coreId) root.build() }
    }
    property string builtCore

    function bandOf(it, now) {
        if (idOf(it) === coreId) return 0
        if (!it.lastPlayed) return 5
        const age = now - it.lastPlayed
        return age < 86400 ? 1 : age < 7 * 86400 ? 2 : age < 30 * 86400 ? 3 : 4
    }

    function build() {
        const started = Date.now()
        rebuild_()
        clock.built(Date.now() - started)
    }
    function rebuild_() {
        const now = Date.now() / 1000
        // Songs: everything played first, then as many of the rest as fit.
        const list = songs ? items.filter(it => it.lastPlayed > 0 || idOf(it) === coreId)
                                  .concat(items.filter(it => !it.lastPlayed && idOf(it) !== coreId)).slice(0, maxStars)
                           : items.slice(0, maxStars)
        const bands = [[], [], [], [], [], []]
        for (const it of list) bands[bandOf(it, now)].push(it)
        let most = 1
        for (const it of list) if (it.plays > most) most = it.plays
        const sizeOf = songs ? (it, b) => b === 0 ? 112 : b === 5 ? 20 : 26 + 40 * Math.sqrt(it.plays / most)
                             : (it, b) => b === 0 ? 132 : b === 5 ? 34 : 38 + 52 * Math.sqrt(it.plays / most)
        const ls = [], rs = []
        let r = 0
        bands.forEach((band, b) => {
            if (!band.length) return
            if (b === 0) {
                ls.push({ r: 0, band: 0, stars: [{ item: band[0], a: 0, s: sizeOf(band[0], 0) }] })
                rs.push({ r: 0, label: bandNames[0], count: 1, band: 0 })
                r = 66 + 40
                return
            }
            band.sort((x, y) => (x.artist || "").localeCompare(y.artist || "") || (x.title || "").localeCompare(y.title || ""))
            let big = 0
            for (const it of band) big = Math.max(big, sizeOf(it, b))
            const step = big + (songs ? 6 : 12)
            const inner = r + 30
            let lane = inner + step / 2, k = 0
            while (k < band.length) {
                const fit = Math.max(6, Math.floor(2 * Math.PI * lane / step))
                const n = Math.min(fit, band.length - k)
                const stars = []
                for (let i = 0; i < n; ++i, ++k)
                    stars.push({ item: band[k], a: 2 * Math.PI * i / n, s: sizeOf(band[k], b) })
                ls.push({ r: lane, band: b, stars: stars })
                if (k < band.length) lane += step
            }
            const total = songs && b === 5 ? items.filter(it => !it.lastPlayed).length : band.length
            rs.push({ r: inner, label: bandNames[b], count: total, band: b })
            r = lane + step / 2
        })
        const edge = r + 20
        hot = null
        chosen = null
        laneItems = []
        rot = ls.map((l, i) => i * 0.7)      // lanes start out of step
        lanes = []
        rings = rs
        lanes = ls
        builtCore = coreId
        port.bounds = Qt.rect(-edge, -edge, 2 * edge, 2 * edge)
        draw()
        clock.awake = Style.motion
    }

    function step(dt) {
        time += ((hot || chosen ? 0 : 1) - time) * Math.min(1, dt * 4)
        for (let i = 0; i < lanes.length; ++i) {
            const l = lanes[i]
            if (l.r > 0) rot[i] += root.speed * time / Math.max(l.r, 140) * dt
        }
        return time > 0.01 || !(hot || chosen)
    }
    function draw() {
        for (let i = 0; i < laneItems.length; ++i)
            if (laneItems[i]) laneItems[i].rotation = rot[i] * 57.29578
        placeMarker()
    }

    // Where a star is in the world, its lane turned.
    function starAt(ref) {
        const l = lanes[ref.lane], st = l.stars[ref.k], a = st.a + rot[ref.lane]
        return { x: l.r * Math.cos(a), y: l.r * Math.sin(a), s: st.s, item: st.item }
    }
    // The star under a world point: the radius picks the lane, the angle the
    // star in it.
    function starUnder(px, py) {
        const r = Math.hypot(px, py)
        for (let i = 0; i < lanes.length; ++i) {
            const l = lanes[i]
            if (l.r === 0) {
                if (r <= l.stars[0].s / 2) return { lane: i, k: 0 }
                continue
            }
            if (Math.abs(r - l.r) > l.stars[0].s / 2 + 40) continue
            const n = l.stars.length
            let a = Math.atan2(py, px) - rot[i]
            a = ((a % (2 * Math.PI)) + 2 * Math.PI) % (2 * Math.PI)
            const k = Math.round(a / (2 * Math.PI / n)) % n
            const p = starAt({ lane: i, k: k })
            if (Math.abs(px - p.x) <= p.s / 2 && Math.abs(py - p.y) <= p.s / 2) return { lane: i, k: k }
        }
        return null
    }
    function act(ref, play) {
        const it = lanes[ref.lane].stars[ref.k].item
        if (songs) player.playPaths([it.path], 0)
        else if (play) player.playAlbum(it.albumId, 0)
        else root.openAlbum(it.albumId)
    }
    function placeMarker() {
        const ref = shownStar
        marker.visible = ref !== null
        if (!ref) return
        const p = starAt(ref)
        marker.x = p.x - p.s / 2 - 4
        marker.y = p.y - p.s / 2 - 4
        marker.width = p.s + 8
        marker.height = p.s + 8
    }
    onShownStarChanged: { placeMarker(); if (!shownStar && Style.motion) clock.awake = true }

    // Play something from the farthest ring that has anything: never
    // played first, then the longest ago.
    function rediscover() {
        const now = Date.now() / 1000
        for (const b of [5, 4, 3]) {
            const pool = items.filter(it => bandOf(it, now) === b)
            if (!pool.length) continue
            if (songs) {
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

    Sim {
        id: clock
        name: "galaxy" + (root.songs ? "-songs" : "")
        shown: root.visible
        onStep: dt => { awake = root.step(dt) }
        onDraw: root.draw()
    }

    MapViewport {
        id: port
        anchors.fill: parent
        onTapped: (wx, wy) => { const h = root.starUnder(wx, wy); if (h) root.act(h, false) }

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
        // One item per lane, turned as a whole; its covers are plain images.
        Repeater {
            model: root.lanes
            delegate: Item {
                id: lane
                required property var modelData
                required property int index
                Component.onCompleted: { root.laneItems[index] = lane; lane.rotation = root.rot[index] * 57.29578 }
                opacity: modelData.band === 5 ? 0.75 : 1
                Repeater {
                    model: lane.modelData.stars
                    delegate: Item {
                        id: star
                        required property var modelData
                        x: lane.modelData.r * Math.cos(modelData.a) - modelData.s / 2
                        y: lane.modelData.r * Math.sin(modelData.a) - modelData.s / 2
                        width: modelData.s
                        height: modelData.s
                        Rectangle {
                            anchors.fill: parent
                            visible: art.status !== Image.Ready
                            color: Qt.hsla((star.modelData.item.albumId.length * 47 % 360) / 360, 0.35, 0.3, 1)
                        }
                        Image {
                            id: art
                            anchors.fill: parent
                            source: "image://cover/" + star.modelData.item.albumId
                            sourceSize: Qt.size(star.width > 64 ? 128 : 64, star.width > 64 ? 128 : 64)
                            asynchronous: true
                            fillMode: Image.PreserveAspectCrop
                        }
                    }
                }
            }
        }
        // The cover under the pointer (or picked with the keys).
        Rectangle {
            id: marker
            z: 20
            visible: false
            color: "transparent"
            radius: Style.small + 3
            border.width: 3
            border.color: Style.accent
        }
        // Each ring named on its top edge with how many it holds.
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
    }

    // One pointer handler for every cover.
    HoverHandler {
        id: pointer
        onPointChanged: {
            const w = port.world.mapFromItem(root, point.position.x, point.position.y)
            const h = root.starUnder(w.x, w.y)
            const same = h === root.hot || (h && root.hot && h.lane === root.hot.lane && h.k === root.hot.k)
            if (!same) root.hot = h
        }
        onHoveredChanged: if (!hovered) root.hot = null
        cursorShape: root.hot ? Qt.PointingHandCursor : Qt.ArrowCursor
    }
    ToolTip {
        parent: root
        visible: root.shownStar !== null
        x: Math.max(8, Math.min(root.width - width - 8, pointer.point.position.x + 16))
        y: Math.max(8, Math.min(root.height - height - 8, pointer.point.position.y + 16))
        text: {
            const ref = root.shownStar
            if (!ref) return ""
            const it = root.lanes[ref.lane].stars[ref.k].item
            return it.title + "\n" + Style.artistName(it.artist) + "\n"
                   + (root.songs ? it.album + "\n" : "") + root.lastText(it)
        }
    }

    // The keys walk the galaxy: left and right along a lane, up and down
    // across lanes, Enter opens (or, for songs, plays), Space plays.
    focus: true
    Keys.onPressed: event => {
        if (!lanes.length) return
        let c = chosen || { lane: 0, k: 0 }
        const n = lanes[c.lane].stars.length
        if (event.key === Qt.Key_Right) c = { lane: c.lane, k: (c.k + 1) % n }
        else if (event.key === Qt.Key_Left) c = { lane: c.lane, k: (c.k - 1 + n) % n }
        else if (event.key === Qt.Key_Down || event.key === Qt.Key_Up) {
            const to = Math.max(0, Math.min(lanes.length - 1, c.lane + (event.key === Qt.Key_Down ? 1 : -1)))
            const a = lanes[c.lane].stars[c.k].a + rot[c.lane] - rot[to]
            const m = lanes[to].stars.length
            c = { lane: to, k: ((Math.round(a / (2 * Math.PI / m)) % m) + m) % m }
        } else if ((event.key === Qt.Key_Return || event.key === Qt.Key_Enter) && chosen) { act(chosen, false); event.accepted = true; return }
        else if (event.key === Qt.Key_Space && chosen) { act(chosen, true); event.accepted = true; return }
        else if (event.key === Qt.Key_Escape && chosen) { chosen = null; event.accepted = true; return }
        else return
        chosen = c
        event.accepted = true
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
