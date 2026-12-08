import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import CymtX

// Every song, as a list, or drawn from the songs themselves (G cycles): a
// graph of who is on songs with whom, a cloud of everyone credited, and a
// galaxy of when you last played each song.
FocusScope {
    id: root
    property bool shown: false
    signal openAlbum(string albumId)
    signal searchFor(string text)

    readonly property var viewNames: [qsTr("List"), qsTr("Graph"), qsTr("Cloud"), qsTr("Galaxy"), qsTr("Sphere")]
    readonly property int view: player.songView
    function cycleView(step) { player.songView = (view + step + viewNames.length) % viewNames.length }

    // What the maps draw: the shown songs, read again only when they or
    // their plays change, since a new snapshot restarts the physics.
    property var snapshot: []
    property string shownKey
    function refresh() {
        if (view === 0 || !shown) return
        const list = tracks.snapshot(20000)
        const key = list.length + "|" + list.map(t => t.plays + ":" + t.lastPlayed).join(",")
                    + "|" + (list.length ? list[0].path + list[list.length - 1].path : "")
        if (key === shownKey) return
        shownKey = key
        snapshot = list
    }
    onViewChanged: refresh()
    onShownChanged: refresh()
    Connections {
        target: tracks
        function onCountChanged() { root.refresh() }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0
        RowLayout {
            Layout.fillWidth: true
            Layout.margins: 24
            Layout.bottomMargin: 12
            ScrambleText {
                target: qsTr("Songs")
                color: Style.text
                font.pixelSize: Style.fontTitle
                font.weight: Font.Bold
            }
            Text {
                textFormat: Text.PlainText
                Layout.leftMargin: 8
                text: qsTr("%n songs", "", tracks.count)
                color: Style.muted
                font.pixelSize: Style.fontBody
            }
            Item { Layout.fillWidth: true }
            ViewTabs {
                names: root.viewNames
                current: root.view
                key: "G"
                onPicked: i => player.songView = i
                Accessible.name: qsTr("Song views")
            }
        }
        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true
            TrackList {
                anchors.fill: parent
                visible: root.view === 0
                focus: root.view === 0
                model: root.shown ? tracks : null
                onOpenAlbum: id => root.openAlbum(id)
            }
            // The maps are made only while shown.
            Loader {
                anchors.fill: parent
                active: root.view > 0 && root.shown
                visible: active && tracks.count > 0
                focus: root.view > 0
                sourceComponent: [null, graphView, cloudView, galaxyView, sphereView][root.view]
            }
            Component { id: graphView; AlbumGraph { songs: true; items: root.snapshot; onSearchFor: t => root.searchFor(t) } }
            Component { id: cloudView; AlbumCloud { songs: true; items: root.snapshot; onOpenAlbum: id => root.openAlbum(id); onSearchFor: t => root.searchFor(t) } }
            Component { id: sphereView; AlbumSphere { songs: true; items: root.snapshot; onOpenAlbum: id => root.openAlbum(id); onSearchFor: t => root.searchFor(t) } }
            Component { id: galaxyView; AlbumGalaxy { songs: true; items: root.snapshot; onOpenAlbum: id => root.openAlbum(id) } }
        }
    }
}
