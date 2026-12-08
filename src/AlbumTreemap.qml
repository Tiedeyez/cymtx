import QtQuick
import QtQuick.Controls
import CymtX

// The library as a treemap: one block per artist, as big as their hours of
// music, split into their albums by length. The whole library fits on one
// screen, so where the time goes shows at a glance.
Item {
    id: root
    property var items: []
    signal openAlbum(string albumId)
    signal searchFor(string text)

    readonly property int maxAlbums: 1500
    readonly property int gap: 3
    property var blocks: []
    property var tiles: []
    onItemsChanged: relayout.restart()
    onWidthChanged: relayout.restart()
    onHeightChanged: relayout.restart()
    Timer { id: relayout; interval: 30; onTriggered: root.build() }

    // Squarified treemap (Bruls, Huizing, van Wijk): rows of rectangles kept
    // as close to square as they can be. `values` sorted large to small.
    function squarify(values, x, y, w, h) {
        const out = []
        const total = values.reduce((s, v) => s + v, 0)
        if (total <= 0 || w <= 0 || h <= 0) return out
        const areas = values.map(v => v * w * h / total)
        const worst = (row, side) => {
            const s = row.reduce((a, b) => a + b, 0)
            return Math.max(side * side * Math.max(...row) / (s * s), s * s / (side * side * Math.min(...row)))
        }
        let row = [], i = 0
        const flush = () => {
            const s = row.reduce((a, b) => a + b, 0)
            if (w >= h) {
                const cw = s / h
                let yy = y
                for (const a of row) { out.push({ x: x, y: yy, w: cw, h: a / cw }); yy += a / cw }
                x += cw; w -= cw
            } else {
                const rh = s / w
                let xx = x
                for (const a of row) { out.push({ x: xx, y: y, w: a / rh, h: rh }); xx += a / rh }
                y += rh; h -= rh
            }
            row = []
        }
        while (i < areas.length) {
            const side = Math.min(w, h)
            if (!row.length || worst(row.concat([areas[i]]), side) <= worst(row, side))
                row.push(areas[i++])
            else
                flush()
        }
        if (row.length) flush()
        return out
    }

    function build() {
        const by = {}
        for (const it of items.slice(0, maxAlbums)) {
            const k = it.artist || ""
            const g = by[k] || (by[k] = { name: k, albums: [], time: 0 })
            g.albums.push(it)
            g.time += Math.max(60, it.duration)
        }
        const groups = Object.values(by).sort((a, b) => b.time - a.time)
        const area = squarify(groups.map(g => g.time), 16, 0, width - 32, height - 16)
        const bl = [], tl = []
        groups.forEach((g, gi) => {
            const r = area[gi]
            if (!r) return
            bl.push({ name: g.name, x: r.x, y: r.y, w: r.w, h: r.h, count: g.albums.length, time: g.time })
            g.albums.sort((a, b) => Math.max(60, b.duration) - Math.max(60, a.duration))
            const inner = squarify(g.albums.map(a => Math.max(60, a.duration)), r.x + gap, r.y + gap, r.w - 2 * gap, r.h - 2 * gap)
            g.albums.forEach((a, ai) => {
                const t = inner[ai]
                if (t && t.w >= 2 && t.h >= 2) tl.push({ item: a, x: t.x, y: t.y, w: t.w, h: t.h })
            })
        })
        blocks = bl
        tiles = tl
    }

    Repeater {
        model: root.tiles
        delegate: Item {
            id: tile
            required property var modelData
            x: modelData.x + 1
            y: modelData.y + 1
            width: modelData.w - 2
            height: modelData.h - 2
            clip: true
            activeFocusOnTab: true
            readonly property bool lit: tileHover.hovered || activeFocus
            readonly property real side: Math.max(width, height)
            CoverArt {
                x: (tile.width - tile.side) / 2
                y: (tile.height - tile.side) / 2
                width: tile.side
                height: tile.side
                albumId: tile.modelData.item.albumId
                title: tile.modelData.item.title
                size: tile.side > 160 ? 512 : 256
                corner: 0
                scale: tile.lit && Style.motion ? 1.06 : 1
                Behavior on scale { NumberAnimation { duration: Style.smooth; easing.type: Easing.OutCubic } }
            }
            // The title, where the tile has room for it.
            Rectangle {
                visible: tile.width > 110 && tile.height > 70
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                height: label.implicitHeight + 10
                color: Qt.alpha(Style.window, 0.88)
                Text {
                    id: label
                    anchors.fill: parent
                    anchors.margins: 5
                    textFormat: Text.PlainText
                    text: tile.modelData.item.title + "  ·  " + Style.hours(tile.modelData.item.duration)
                    color: Style.text
                    font.pixelSize: Style.fontSmall
                    elide: Text.ElideRight
                }
            }
            Rectangle {
                anchors.fill: parent
                color: "transparent"
                border.width: 3
                border.color: Style.accent
                visible: tile.lit || player.albumId === tile.modelData.item.albumId
            }
            ToolTip.visible: lit
            ToolTip.delay: 250
            ToolTip.text: modelData.item.title + "\n" + Style.artistName(modelData.item.artist) + "\n"
                          + Style.hours(modelData.item.duration) + " · " + qsTr("%n songs", "", modelData.item.tracks)
            HoverHandler { id: tileHover; cursorShape: Qt.PointingHandCursor }
            TapHandler { onTapped: root.openAlbum(tile.modelData.item.albumId) }
            Keys.onReturnPressed: root.openAlbum(modelData.item.albumId)
            Keys.onEnterPressed: root.openAlbum(modelData.item.albumId)
            Keys.onSpacePressed: player.playAlbum(modelData.item.albumId, 0)
            Accessible.role: Accessible.Button
            Accessible.name: modelData.item.title + ", " + Style.artistName(modelData.item.artist)
        }
    }
    // Artist outlines and names over the tiles.
    Repeater {
        model: root.blocks
        delegate: Item {
            id: block
            required property var modelData
            x: modelData.x
            y: modelData.y
            width: modelData.w
            height: modelData.h
            Rectangle {
                anchors.fill: parent
                color: "transparent"
                border.width: 2
                border.color: Style.window
            }
            Rectangle {
                id: tag
                visible: block.width > 90 && block.height > 40
                x: 6
                y: 6
                width: Math.min(block.width - 12, name.implicitWidth + 14)
                height: name.implicitHeight + 8
                radius: Style.small
                color: tagHover.hovered ? Style.accentFill : Qt.alpha(Style.window, 0.9)
                Text {
                    id: name
                    anchors.fill: parent
                    anchors.leftMargin: 7
                    anchors.rightMargin: 7
                    verticalAlignment: Text.AlignVCenter
                    textFormat: Text.PlainText
                    text: Style.artistName(block.modelData.name) + "  " + Style.hours(block.modelData.time)
                    color: tagHover.hovered ? Style.accentInk : Style.text
                    font.pixelSize: Style.fontSmall + 1
                    font.weight: Font.DemiBold
                    elide: Text.ElideRight
                }
                HoverHandler { id: tagHover; cursorShape: Qt.PointingHandCursor }
                TapHandler { onTapped: root.searchFor(block.modelData.name) }
                ToolTip.visible: tagHover.hovered
                ToolTip.delay: 250
                ToolTip.text: qsTr("%n albums", "", block.modelData.count) + "\n" + qsTr("Click to search for them")
            }
        }
    }
}
