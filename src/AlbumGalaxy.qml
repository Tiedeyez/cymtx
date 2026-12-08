import QtQuick
import QtQuick.Controls
import CymtX

// The library as a galaxy: covers on a sunflower spiral, the albums with the
// most songs and plays biggest and nearest the core. It turns slowly while
// the pointer is elsewhere.
Item {
    id: root
    property var items: []
    signal openAlbum(string albumId)

    readonly property int maxAlbums: 1500
    property var stars: []
    property var orbits: []
    property real worldR: 1
    onItemsChanged: build()
    Component.onCompleted: build()

    function build() {
        const list = items.slice(0, maxAlbums)
        const weight = it => it.tracks + it.plays
        list.sort((a, b) => weight(b) - weight(a))
        const most = Math.max(1, ...list.map(weight))
        const golden = Math.PI * (3 - Math.sqrt(5))
        const out = []
        let area = 0, far = 0
        list.forEach((it, i) => {
            const s = 28 + 68 * Math.sqrt(weight(it) / most)
            const room = (s + 10) * (s + 10) * 1.15
            area += room
            const r = Math.sqrt(Math.max(0, area - room / 2) / Math.PI)
            const a = i * golden
            out.push({ item: it, x: r * Math.cos(a), y: r * Math.sin(a), s: s })
            far = Math.max(far, r + s / 2)
        })
        worldR = far + 40
        for (const p of out) { p.x += worldR; p.y += worldR }
        orbits = [0.25, 0.5, 0.75, 1].map(f => f * far)
        stars = out
    }

    MapViewport {
        id: port
        anchors.fill: parent
        worldWidth: root.worldR * 2
        worldHeight: root.worldR * 2
        minScale: 0.05

        Item {
            id: spin
            width: root.worldR * 2
            height: root.worldR * 2
            RotationAnimation on rotation {
                from: 0
                to: 360
                duration: 300000
                loops: Animation.Infinite
                running: Style.motion && root.visible
                paused: running && inside.hovered
            }
            Repeater {
                model: root.orbits
                delegate: Rectangle {
                    required property real modelData
                    x: root.worldR - modelData
                    y: root.worldR - modelData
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
                    required property var modelData
                    x: modelData.x - width / 2
                    y: modelData.y - height / 2
                    width: modelData.s
                    height: modelData.s
                    rotation: -spin.rotation   // covers stay upright
                    coverSize: modelData.s > 64 ? 256 : 128
                    albumId: modelData.item.albumId
                    title: modelData.item.title
                    artist: modelData.item.artist
                    detail: qsTr("%n songs", "", modelData.item.tracks)
                            + (modelData.item.plays > 0 ? " · " + qsTr("%n plays", "", modelData.item.plays) : "")
                    onOpened: id => root.openAlbum(id)
                }
            }
        }
    }
    HoverHandler { id: inside }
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
