import QtQuick
import QtQuick.Controls
import CymtX

// A surface larger than the window: drag to move, scroll to zoom around
// the pointer, and the buttons zoom or fit it back in view. Children go on
// the world, laid out in its own coordinates (worldWidth x worldHeight).
Item {
    id: port
    default property alias content: world.data
    property real worldWidth: 1
    property real worldHeight: 1
    property real minScale: 0.1
    property real maxScale: 3
    readonly property real fitScale: Math.min(maxScale, Math.max(minScale,
        Math.min((width - 48) / worldWidth, (height - 48) / worldHeight)))
    readonly property alias world: world
    clip: true

    function fit() {
        world.scale = fitScale
        world.x = (width - worldWidth * world.scale) / 2
        world.y = (height - worldHeight * world.scale) / 2
    }
    function zoom(factor) {
        const s = Math.max(minScale, Math.min(maxScale, world.scale * factor))
        const cx = width / 2, cy = height / 2
        world.x = cx - (cx - world.x) * s / world.scale
        world.y = cy - (cy - world.y) * s / world.scale
        world.scale = s
    }
    onWorldWidthChanged: fitLater.restart()
    onWorldHeightChanged: fitLater.restart()
    onWidthChanged: fitLater.restart()
    onHeightChanged: fitLater.restart()
    // Fit once the size settles, not on every step of a window resize.
    Timer { id: fitLater; interval: 30; onTriggered: port.fit() }

    Item {
        id: world
        width: port.worldWidth
        height: port.worldHeight
        transformOrigin: Item.TopLeft
        onScaleChanged: {
            if (scale < port.minScale) scale = port.minScale
            else if (scale > port.maxScale) scale = port.maxScale
        }
    }

    DragHandler {
        target: world
        cursorShape: active ? Qt.ClosedHandCursor : Qt.ArrowCursor
    }
    WheelHandler {
        target: world
        property: "scale"
        targetTransformAroundCursor: true
        acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
    }
    PinchHandler {
        target: world
        minimumScale: port.minScale
        maximumScale: port.maxScale
    }

    Row {
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.margins: 16
        spacing: 6
        Repeater {
            model: [["−", qsTr("Zoom out"), 1 / 1.25], ["+", qsTr("Zoom in"), 1.25], ["⤢", qsTr("Fit to window"), 0]]
            delegate: Button {
                required property var modelData
                text: modelData[0]
                width: Style.target
                height: Style.target
                font.pixelSize: Style.fontLarge
                focusPolicy: Qt.TabFocus
                flat: true
                ToolTip.visible: hovered
                ToolTip.text: modelData[1]
                Accessible.name: modelData[1]
                onClicked: modelData[2] ? port.zoom(modelData[2]) : port.fit()
            }
        }
    }
}
