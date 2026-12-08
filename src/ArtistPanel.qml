import QtQuick
import QtQuick.Controls
import CymtX

// One artist picked on a map: their counts, Play, Add to queue and Search,
// and their albums to open. `w` is {name, songs, plays, albums: [album]}.
Rectangle {
    id: panel
    property var w: null
    property int related: 0          // names it shares albums with
    property bool bySongs: false     // play every song crediting them, not their albums
    signal closed()
    signal openAlbum(string albumId)
    signal searchFor(string text)
    visible: w !== null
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
                onClicked: panel.closed()
            }
        }
        Text {
            width: parent.width
            textFormat: Text.PlainText
            text: panel.w ? panel.stats() : ""
            color: Style.muted
            font.pixelSize: Style.fontBody
            wrapMode: Text.Wrap
        }
        Text {
            width: parent.width
            visible: panel.related > 0
            textFormat: Text.PlainText
            text: qsTr("Shares albums with %n others, lit in the cloud", "", panel.related)
            color: Style.accentText
            font.pixelSize: Style.fontSmall + 1
            wrapMode: Text.Wrap
        }
        Flow {
            width: parent.width
            spacing: 8
            AccentButton {
                text: qsTr("Play")
                onClicked: { const p = panel.paths(); if (p.length) player.playPaths(p, 0) }
            }
            Button {
                text: qsTr("Add to queue")
                flat: true
                onClicked: { const p = panel.paths(); if (p.length) player.enqueue(p) }
            }
            Button {
                text: qsTr("Search")
                flat: true
                onClicked: { const n = panel.w.name; panel.closed(); panel.searchFor(n) }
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
                onOpened: id => panel.openAlbum(id)
            }
        }
    }

    function stats() {
        return qsTr("%n albums", "", w.albums.length) + " · " + qsTr("%n songs", "", w.songs)
             + (w.plays > 0 ? " · " + qsTr("%n plays", "", w.plays) : "")
    }
    // Their songs: every song crediting them, or every song on their albums.
    function paths() {
        if (!w) return []
        if (bySongs) return library.pathsCrediting(w.name)
        let out = []
        for (const a of w.albums) out = out.concat(library.albumPaths(a.albumId))
        return out
    }
}
