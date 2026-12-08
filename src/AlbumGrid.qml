import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import CymtX

// Every album as a cover, or the whole library drawn another way: a graph
// of artists, a word cloud, a timeline, a treemap or a galaxy (G cycles).
// In the grid arrow keys move, Enter opens, Space still plays.
FocusScope {
    id: root
    signal openAlbum(string albumId)
    signal chooseFolder()
    signal searchFor(string text)

    readonly property var viewNames: [qsTr("Grid"), qsTr("Graph"), qsTr("Cloud"), qsTr("Timeline"), qsTr("Treemap"), qsTr("Galaxy")]
    readonly property int view: player.albumView
    function cycleView(step) { player.albumView = (view + step + viewNames.length) % viewNames.length }

    // What the maps draw: the shown albums, read again when they change.
    property var snapshot: []
    // A new snapshot restarts the maps' physics, so only when the shown
    // albums or their plays really changed (the count signal also fires
    // for a re-sort and during scans).
    property string shownKey
    function refresh() {
        if (view === 0) return
        const list = albums.snapshot()
        const key = list.map(a => a.albumId + ":" + a.plays + ":" + a.tracks).join("|")
        if (key === shownKey) return
        shownKey = key
        snapshot = list
    }
    onViewChanged: refresh()
    Connections {
        target: albums
        function onCountChanged() { root.refresh() }
    }
    Component.onCompleted: refresh()

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        RowLayout {
            Layout.fillWidth: true
            Layout.margins: 24
            Layout.bottomMargin: 12
            ScrambleText {
                target: qsTr("Albums")
                color: Style.text
                font.pixelSize: Style.fontTitle
                font.weight: Font.Bold
            }
            Text {
                textFormat: Text.PlainText
                Layout.leftMargin: 8
                Layout.alignment: Qt.AlignBaseline
                text: albums.query.length ? qsTr("%n matching", "", albums.count) : ""
                color: Style.muted
                font.pixelSize: Style.fontBody
            }
            Item { Layout.fillWidth: true }
            // The ways to see the library, as a row of tabs.
            Row {
                Layout.rightMargin: 12
                spacing: 2
                Accessible.role: Accessible.PageTabList
                Accessible.name: qsTr("Album views")
                Repeater {
                    model: root.viewNames
                    delegate: Rectangle {
                        id: tab
                        required property string modelData
                        required property int index
                        readonly property bool on: root.view === index
                        width: tabText.implicitWidth + 22
                        height: 34
                        radius: Style.small
                        color: on ? Style.accentFill : tabHover.hovered || activeFocus ? Style.hover : "transparent"
                        Behavior on color { ColorAnimation { duration: Style.quick } }
                        activeFocusOnTab: true
                        Text {
                            id: tabText
                            anchors.centerIn: parent
                            textFormat: Text.PlainText
                            text: tab.modelData
                            color: tab.on ? Style.accentInk : Style.text
                            font.pixelSize: Style.fontBody
                            font.weight: tab.on ? Font.Bold : Font.Normal
                        }
                        HoverHandler { id: tabHover; cursorShape: Qt.PointingHandCursor }
                        TapHandler { onTapped: player.albumView = tab.index }
                        Keys.onReturnPressed: player.albumView = index
                        Keys.onSpacePressed: player.albumView = index
                        ToolTip.visible: tabHover.hovered
                        ToolTip.delay: 500
                        ToolTip.text: qsTr("Show albums as: %1 (G)").arg(modelData)
                        Accessible.role: Accessible.PageTab
                        Accessible.name: modelData
                        Accessible.checked: on
                    }
                }
            }
            ComboBox {
                visible: root.view === 0
                Layout.preferredWidth: 200
                model: [qsTr("Recently added"), qsTr("Artist"), qsTr("Title")]
                currentIndex: albums.sort
                onActivated: i => albums.sort = i
                focusPolicy: Qt.NoFocus
                Material.roundedScale: Style.radius
                Accessible.name: qsTr("Sort albums")
            }
        }

        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true

            // The other views are made only while shown.
            Loader {
                anchors.fill: parent
                active: root.view > 0
                visible: active && albums.count > 0
                focus: root.view > 0
                sourceComponent: [null, graphView, cloudView, timelineView, treemapView, galaxyView][root.view]
            }
            Component { id: graphView; AlbumGraph { items: root.snapshot; onOpenAlbum: id => root.openAlbum(id); onSearchFor: t => root.searchFor(t) } }
            Component { id: cloudView; AlbumCloud { items: root.snapshot; onSearchFor: t => root.searchFor(t) } }
            Component { id: timelineView; AlbumTimeline { items: root.snapshot; onOpenAlbum: id => root.openAlbum(id) } }
            Component { id: treemapView; AlbumTreemap { items: root.snapshot; onOpenAlbum: id => root.openAlbum(id); onSearchFor: t => root.searchFor(t) } }
            Component { id: galaxyView; AlbumGalaxy { items: root.snapshot; onOpenAlbum: id => root.openAlbum(id) } }

            GridView {
                id: grid
                SmoothWheel { flickable: grid }
                anchors.fill: parent
                anchors.leftMargin: 16
                visible: root.view === 0
                clip: true
                focus: root.view === 0
                model: albums
                readonly property int columns: Math.max(2, Math.floor((width - 8) / 196))
                cellWidth: Math.floor((width - 8) / columns)
                cellHeight: cellWidth + 64
                keyNavigationWraps: false
                highlightFollowsCurrentItem: true
                currentIndex: 0
                ScrollBar.vertical: PixelScrollBar {}
                Keys.onReturnPressed: root.openAlbum(albums.idAt(currentIndex))
                Keys.onEnterPressed: root.openAlbum(albums.idAt(currentIndex))

                delegate: Item {
                    id: cell
                    required property int index
                    required property string albumId
                    required property string title
                    required property string artist
                    required property int year
                    required property int tracks
                    width: grid.cellWidth
                    height: grid.cellHeight
                    // Tiles drift up into place as they come into view, a few
                    // at a time across each row.
                    opacity: 0
                    transform: Translate { id: rise; y: Style.motion ? 18 : 0 }
                    Component.onCompleted: arrive.start()
                    SequentialAnimation {
                        id: arrive
                        PauseAnimation { duration: Style.motion ? Math.max(0, cell.index % Math.max(1, grid.columns)) * 35 : 0 }
                        ParallelAnimation {
                            NumberAnimation { target: cell; property: "opacity"; to: 1; duration: Style.smooth; easing.type: Easing.OutCubic }
                            NumberAnimation { target: rise; property: "y"; to: 0; duration: Style.gentle; easing.type: Easing.OutQuint }
                        }
                    }
                    readonly property bool current: grid.currentIndex === index && grid.activeFocus
                    readonly property bool playingHere: player.albumId === albumId

                    Rectangle {
                        anchors.fill: parent
                        anchors.margins: 6
                        radius: Style.small
                        color: hover.hovered || cell.current ? Style.raised : "transparent"
                        Behavior on color { ColorAnimation { duration: Style.quick; easing.type: Easing.OutCubic } }
                        // Selection and hover as pixel corner marks, not a frame.
                        PixelBrackets {
                            shown: hover.hovered || cell.current
                            color: cell.current ? Style.accent : Style.muted
                            arm: 14
                            thickness: cell.current ? 3 : 2
                        }
                    }

                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: 14
                        spacing: 4
                        Item {
                            Layout.fillWidth: true
                            Layout.preferredHeight: width
                            // The cover lifts a little under the pointer.
                            scale: hover.hovered && Style.motion ? 1.035 : 1
                            Behavior on scale { NumberAnimation { duration: Style.smooth; easing.type: Easing.OutCubic } }
                            CoverArt {
                                id: tile
                                anchors.fill: parent
                                albumId: cell.albumId
                                title: cell.title
                                size: 256
                            }
                            // Play straight from the grid.
                            IconButton {
                                anchors.right: parent.right
                                anchors.bottom: parent.bottom
                                anchors.margins: 8
                                primary: true
                                visible: hover.hovered
                                glyph: "play"
                                tip: qsTr("Play %1").arg(cell.title)
                                onClicked: player.playAlbum(cell.albumId, 0)
                            }
                            Glyph {
                                visible: cell.playingHere && !hover.hovered
                                anchors.right: parent.right
                                anchors.bottom: parent.bottom
                                anchors.margins: 10
                                name: "cymtx"
                                color: Style.accent
                                width: 26
                                height: 26
                            }
                        }
                        Text {
                            textFormat: Text.PlainText
                            Layout.fillWidth: true
                            Layout.topMargin: 4
                            text: cell.title
                            color: cell.playingHere ? Style.accentText : Style.text
                            font.pixelSize: Style.fontBody
                            font.weight: Font.DemiBold
                            elide: Text.ElideRight
                        }
                        Text {
                            textFormat: Text.PlainText
                            Layout.fillWidth: true
                            text: Style.artistName(cell.artist) + (cell.year > 0 ? " · " + cell.year : "")
                            color: Style.muted
                            font.pixelSize: Style.fontSmall + 1
                            elide: Text.ElideRight
                        }
                    }

                    HoverHandler { id: hover }
                    TapHandler {
                        onTapped: { grid.currentIndex = cell.index; grid.forceActiveFocus(); root.openAlbum(cell.albumId) }
                    }
                    Accessible.role: Accessible.ListItem
                    Accessible.name: cell.title + ", " + Style.artistName(cell.artist)
                }

            }
            EmptyState {
                anchors.centerIn: parent
                visible: albums.count === 0
                busy: library.scanning
                headline: library.scanning ? qsTr("Reading your music")
                        : albums.query.length ? qsTr("No matches") : qsTr("No music yet")
                body: library.scanning ? qsTr("%n files so far. Albums appear when CymtX has read them all.", "", library.scanned)
                    : albums.query.length ? qsTr("No albums match “%1”. Try fewer or shorter words.").arg(albums.query)
                    : qsTr("CymtX looked in %1 and found no songs. Choose the folder your music is in, or drop songs on this window.")
                          .arg(library.folders.join(", "))
                action: !library.scanning && !albums.query.length ? qsTr("Choose your music folder") : ""
                onActed: root.chooseFolder()
            }
        }
    }
}
