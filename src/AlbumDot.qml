import QtQuick
import QtQuick.Controls
import CymtX

// One album in the library maps: its cover, its name on hover or focus.
// A click or Enter opens it, Space plays it.
Item {
    id: dot
    property string albumId
    property string title
    property string artist
    property string detail       // a second line under the artist, in the tip
    property int coverSize: 128
    property bool grows: true        // swell under the pointer (off where a transform places it)
    // Maps with physics let a cover be picked up and thrown.
    property bool draggable: false
    readonly property bool dragging: grab.active
    signal opened(string albumId)
    signal held()
    signal pulled(point scene)       // while held: where the pointer is
    signal dropped(point velocity)   // let go, with the pointer's speed (scene px/s)

    activeFocusOnTab: true
    readonly property bool lit: hover.hovered || activeFocus
    readonly property bool playingHere: player.albumId === albumId
    z: lit ? 10 : 0
    scale: lit && grows && Style.motion ? 1.12 : 1
    Behavior on scale { NumberAnimation { duration: Style.quick; easing.type: Easing.OutCubic } }

    CoverArt {
        anchors.fill: parent
        albumId: dot.albumId
        title: dot.title
        size: dot.coverSize
    }
    Rectangle {
        anchors.fill: parent
        anchors.margins: -3
        radius: Style.small + 3
        color: "transparent"
        border.width: dot.lit ? 3 : 2
        border.color: dot.lit ? Style.accent : Style.accentText
        visible: dot.lit || dot.playingHere
    }

    ToolTip.visible: lit
    ToolTip.delay: 250
    ToolTip.text: title + "\n" + Style.artistName(artist) + (detail.length ? "\n" + detail : "")

    HoverHandler { id: hover; cursorShape: Qt.PointingHandCursor }
    TapHandler { onTapped: dot.opened(dot.albumId) }
    DragHandler {
        id: grab
        enabled: dot.draggable
        target: null
        // Once a cover is picked up, the map's own panning can't take it.
        grabPermissions: PointerHandler.TakeOverForbidden
        cursorShape: Qt.ClosedHandCursor
        onActiveChanged: active ? dot.held() : dot.dropped(centroid.velocity)
        onCentroidChanged: if (active) dot.pulled(centroid.scenePosition)
    }
    Keys.onReturnPressed: opened(albumId)
    Keys.onEnterPressed: opened(albumId)
    Keys.onSpacePressed: player.playAlbum(albumId, 0)
    Accessible.role: Accessible.Button
    Accessible.name: title + ", " + Style.artistName(artist)
}
