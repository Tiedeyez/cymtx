import QtQuick
import QtQuick.Controls
import CymtX

// The library by year, as a bar chart built of covers: each year's albums
// stack up from the axis, wrapping into a wider bar when a year has more
// than fit the height. Albums with no year stand at the end.
Item {
    id: root
    property var items: []
    signal openAlbum(string albumId)

    readonly property int maxAlbums: 2000
    readonly property int cover: 56
    readonly property int cell: cover + 6
    readonly property int axisRoom: 56
    readonly property int rows: Math.max(2, Math.floor((height - axisRoom - 72) / cell))
    property var columns: []
    onItemsChanged: build()
    onRowsChanged: build()
    Component.onCompleted: build()

    function build() {
        const by = {}
        let lo = 9999, hi = 0
        for (const it of items.slice(0, maxAlbums)) {
            (by[it.year] || (by[it.year] = [])).push(it)
            if (it.year > 0) { lo = Math.min(lo, it.year); hi = Math.max(hi, it.year) }
        }
        const cols = []
        let x = 24
        const add = (year, list) => {
            list = list || []
            list.sort((a, b) => a.artist.localeCompare(b.artist) || a.title.localeCompare(b.title))
            const wide = Math.max(1, Math.ceil(list.length / rows))
            const w = list.length ? wide * cell + 10 : 18
            cols.push({ year: year, list: list, x: x, w: w, wide: wide })
            x += w
        }
        if (hi > 0)
            for (let y = lo; y <= hi; ++y) add(y, by[y])
        if (by[0] && by[0].length) { x += 24; add(0, by[0]) }
        columns = cols
        flick.contentWidth = x + 24
    }

    Flickable {
        id: flick
        anchors.fill: parent
        clip: true
        flickableDirection: Flickable.HorizontalFlick
        contentHeight: height
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.horizontal: ScrollBar { policy: ScrollBar.AsNeeded }

        // The axis.
        Rectangle {
            x: 16
            y: flick.height - root.axisRoom
            width: flick.contentWidth - 32
            height: 2
            color: Style.line
        }

        Repeater {
            model: root.columns
            delegate: Item {
                id: column
                required property var modelData
                x: modelData.x
                width: modelData.w
                height: flick.height
                readonly property int count: modelData.list.length
                readonly property int high: Math.min(root.rows, count)
                // Labels every year with albums, and each fifth year between.
                Text {
                    visible: column.count > 0 || column.modelData.year % 5 === 0
                    anchors.horizontalCenter: parent.horizontalCenter
                    y: flick.height - root.axisRoom + 10
                    textFormat: Text.PlainText
                    text: column.modelData.year > 0 ? column.modelData.year : qsTr("No year")
                    color: column.count > 0 ? Style.text : Style.faint
                    font.pixelSize: column.count > 0 ? Style.fontBody : Style.fontSmall
                    font.weight: column.count > 0 ? Font.DemiBold : Font.Normal
                    rotation: column.count > 0 && column.width < 44 ? -45 : 0
                }
                Rectangle {
                    visible: column.count === 0 && column.modelData.year % 5 === 0
                    anchors.horizontalCenter: parent.horizontalCenter
                    y: flick.height - root.axisRoom - 4
                    width: 2
                    height: 8
                    color: Style.line
                }
                // How many, over the bar.
                Text {
                    visible: column.count > 0
                    anchors.horizontalCenter: parent.horizontalCenter
                    y: flick.height - root.axisRoom - 8 - column.high * root.cell - 24
                    textFormat: Text.PlainText
                    text: column.count
                    color: Style.accentText
                    font.pixelSize: Style.fontBody
                    font.weight: Font.Bold
                }
                Repeater {
                    model: column.modelData.list
                    delegate: AlbumDot {
                        id: bar
                        required property var modelData
                        required property int index
                        readonly property int stack: index % root.rows
                        readonly property int lane: Math.floor(index / root.rows)
                        x: 5 + lane * root.cell
                        y: flick.height - root.axisRoom - 8 - (stack + 1) * root.cell + 6
                        width: root.cover
                        height: root.cover
                        coverSize: 128
                        albumId: modelData.albumId
                        title: modelData.title
                        artist: modelData.artist
                        detail: qsTr("%n songs", "", modelData.tracks)
                        onOpened: id => root.openAlbum(id)
                        // Bars grow up from the axis as the view opens.
                        opacity: 0
                        Component.onCompleted: grow.start()
                        NumberAnimation {
                            id: grow
                            target: bar
                            property: "opacity"
                            to: 1
                            duration: Style.motion ? Style.smooth + bar.stack * 25 : 0
                            easing.type: Easing.OutCubic
                        }
                    }
                }
            }
        }
    }
    // A mouse wheel scrolls the years sideways.
    WheelHandler {
        acceptedDevices: PointerDevice.Mouse
        onWheel: event => {
            const d = event.angleDelta.y !== 0 ? event.angleDelta.y : event.angleDelta.x
            flick.contentX = Math.max(0, Math.min(flick.contentWidth - flick.width, flick.contentX - d))
        }
    }
}
