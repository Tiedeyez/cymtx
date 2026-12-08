import QtQuick
import QtQuick.Controls
import CymtX

// The library as a graph: each artist a hub with its albums around it, and
// a line between two artists when one is credited on the other's songs.
// Click a hub to search for that artist.
Item {
    id: root
    property var items: []
    signal openAlbum(string albumId)
    signal searchFor(string text)

    readonly property int node: 44
    readonly property int maxAlbums: 800
    readonly property int maxHubs: 160
    property var hubs: []
    property var nodes: []
    property var spokes: []
    property var links: []
    property real worldW: 1
    property real worldH: 1
    property int hot: -1          // the hub under the pointer
    onItemsChanged: build()
    Component.onCompleted: build()

    function build() {
        // An album hangs off its first-billed artist; the others it credits
        // get a hub of their own, linked to it.
        const byArtist = {}, order = [], credits = []
        const hubOf = k => { if (!(k in byArtist)) { byArtist[k] = []; order.push(k) } return k }
        for (const it of items.slice(0, maxAlbums)) {
            const names = Style.credited(it.artist)
            byArtist[hubOf(names[0])].push(it)
            for (const other of names.slice(1)) { hubOf(other); credits.push([names[0], other]) }
        }
        let groups = order.map(k => ({ name: k, albums: byArtist[k] }))
        groups.sort((a, b) => b.albums.length - a.albums.length)
        groups = groups.slice(0, maxHubs)

        // Albums ring their hub, outward in as many rings as they need.
        const step = node + 10
        for (const g of groups) {
            g.r = 20 + 5 * Math.sqrt(g.albums.length)
            g.slots = []
            let ring = g.r + 16 + node / 2, left = g.albums.length
            while (left > 0) {
                const fit = Math.max(1, Math.floor(2 * Math.PI * ring / step))
                const n = Math.min(fit, left)
                for (let i = 0; i < n; ++i) {
                    const a = 2 * Math.PI * i / n - Math.PI / 2 + (g.slots.length ? 0.35 : 0)
                    g.slots.push({ dx: ring * Math.cos(a), dy: ring * Math.sin(a) })
                }
                left -= n
                if (left > 0) ring += step
            }
            g.R = g.albums.length ? ring + node / 2 + 22 : g.r + 22
        }

        // Pack the groups along a spiral, biggest at the centre.
        const placed = [], b = 26 / (2 * Math.PI), gap = 36
        let t = 0
        for (const g of groups) {
            let tt = placed.length ? t * 0.5 : 0
            for (;;) {
                const rr = b * tt, x = rr * Math.cos(tt), y = rr * Math.sin(tt)
                if (placed.every(p => Math.hypot(p.x - x, p.y - y) >= p.R + g.R + gap)) {
                    g.x = x; g.y = y; break
                }
                tt += 18 / Math.max(rr, 18)
            }
            placed.push(g)
            t = tt
        }

        let x0 = 0, y0 = 0, x1 = 1, y1 = 1
        for (const g of groups) {
            x0 = Math.min(x0, g.x - g.R); y0 = Math.min(y0, g.y - g.R)
            x1 = Math.max(x1, g.x + g.R); y1 = Math.max(y1, g.y + g.R)
        }
        const pad = 40
        const h = [], n = [], s = []
        groups.forEach((g, gi) => {
            const cx = g.x - x0 + pad, cy = g.y - y0 + pad
            h.push({ name: g.name, x: cx, y: cy, r: g.r, R: g.R, count: g.albums.length,
                     songs: g.albums.reduce((sum, a) => sum + a.tracks, 0) })
            g.albums.forEach((a, i) => {
                const nx = cx + g.slots[i].dx, ny = cy + g.slots[i].dy
                n.push({ item: a, x: nx, y: ny, hub: gi })
                s.push({ x1: cx, y1: cy, x2: nx, y2: ny, hub: gi })
            })
        })

        // Who appears on whose songs: a guest credit naming another hub.
        const pats = groups.map(g => g.name.length >= 3
            ? new RegExp("(^|[^a-z0-9])" + g.name.replace(/[.*+?^${}()|[\]\\]/g, "\\$&") + "($|[^a-z0-9])", "i")
            : null)
        const weight = {}
        const index = {}
        groups.forEach((g, gi) => index[g.name] = gi)
        for (const [a, b] of credits)
            if (a in index && b in index && a !== b) {
                const k = Math.min(index[a], index[b]) + "|" + Math.max(index[a], index[b])
                weight[k] = (weight[k] || 0) + 1
            }
        groups.forEach((g, gi) => {
            for (const a of g.albums)
                for (const guest of a.guests || [])
                    pats.forEach((p, hi) => {
                        if (hi !== gi && p && p.test(guest)) {
                            const k = Math.min(gi, hi) + "|" + Math.max(gi, hi)
                            weight[k] = (weight[k] || 0) + 1
                        }
                    })
        })
        let most = 1
        for (const k in weight) most = Math.max(most, weight[k])
        const l = []
        for (const k in weight) {
            const [i, j] = k.split("|").map(Number)
            l.push({ x1: h[i].x, y1: h[i].y, x2: h[j].x, y2: h[j].y, a: i, b: j, w: weight[k] / most, n: weight[k] })
        }

        worldW = x1 - x0 + 2 * pad
        worldH = y1 - y0 + 2 * pad
        hubs = h; nodes = n; spokes = s; links = l
    }

    component Line: Rectangle {
        property real x1
        property real y1
        property real x2
        property real y2
        x: x1
        y: y1 - height / 2
        width: Math.hypot(x2 - x1, y2 - y1)
        transformOrigin: Item.Left
        rotation: Math.atan2(y2 - y1, x2 - x1) * 180 / Math.PI
        antialiasing: true
    }

    MapViewport {
        id: port
        anchors.fill: parent
        worldWidth: root.worldW
        worldHeight: root.worldH
        minScale: 0.05

        Repeater {
            model: root.links
            delegate: Line {
                required property var modelData
                x1: modelData.x1; y1: modelData.y1; x2: modelData.x2; y2: modelData.y2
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
                x1: modelData.x1; y1: modelData.y1; x2: modelData.x2; y2: modelData.y2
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
                x: modelData.x - modelData.r
                y: modelData.y - modelData.r
                width: modelData.r * 2
                height: modelData.r * 2
                activeFocusOnTab: true
                readonly property bool lit: hubHover.hovered || activeFocus
                onLitChanged: root.hot = lit ? index : (root.hot === index ? -1 : root.hot)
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
                    y: hub.modelData.R - 22 + hub.modelData.r + 2
                    text: Style.artistName(hub.modelData.name)
                    color: hub.lit ? Style.accentText : Style.text
                    font.pixelSize: 22
                    font.weight: Font.DemiBold
                }
                ToolTip.visible: lit
                ToolTip.delay: 250
                ToolTip.text: Style.artistName(modelData.name) + "\n" + qsTr("%n albums", "", modelData.count)
                              + " · " + qsTr("%n songs", "", modelData.songs) + "\n" + qsTr("Click to search for them")
                HoverHandler { id: hubHover; cursorShape: Qt.PointingHandCursor }
                TapHandler { onTapped: root.searchFor(hub.modelData.name) }
                Keys.onReturnPressed: root.searchFor(modelData.name)
                Keys.onEnterPressed: root.searchFor(modelData.name)
                Accessible.role: Accessible.Button
                Accessible.name: Style.artistName(modelData.name) + ", " + qsTr("%n albums", "", modelData.count)
            }
        }
        Repeater {
            model: root.nodes
            delegate: AlbumDot {
                required property var modelData
                x: modelData.x - width / 2
                y: modelData.y - height / 2
                width: root.node
                height: root.node
                coverSize: 96
                albumId: modelData.item.albumId
                title: modelData.item.title
                artist: modelData.item.artist
                detail: modelData.item.year > 0 ? String(modelData.item.year) : ""
                onOpened: id => root.openAlbum(id)
            }
        }
    }
}
