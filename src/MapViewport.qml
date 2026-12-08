import QtQuick
import QtQuick.Controls
import CymtX

// A surface larger than the window. Drag to move it (it coasts when let go),
// scroll or pinch to zoom around the pointer. Until you move it, it keeps
// `bounds` (in world coordinates, which may be negative) fitted in view, so
// a map that is still settling stays framed; the fit button goes back to that.
Item {
    id: port
    default property alias content: world.data
    property rect bounds: Qt.rect(0, 0, 1, 1)
    property real minScale: 0.03
    property real maxScale: 3
    property bool follow: true
    readonly property alias world: world
    // A click on the surface, in world coordinates, for maps that find what
    // is under the pointer themselves.
    signal tapped(real wx, real wy)
    property real vx: 0       // coasting speed after a drag, px/s
    property real vy: 0
    clip: true

    function clampScale(s) { return Math.max(minScale, Math.min(maxScale, s)) }
    function fitted() {
        const b = bounds
        const s = clampScale(Math.min((width - 64) / Math.max(1, b.width), (height - 64) / Math.max(1, b.height)))
        return { s: s, x: width / 2 - (b.x + b.width / 2) * s, y: height / 2 - (b.y + b.height / 2) * s }
    }
    function fit() {
        if (glide.running) return
        const f = fitted()
        world.scale = f.s; world.x = f.x; world.y = f.y
    }
    // Back to the fitted view, gliding there.
    function refit() {
        follow = true
        vx = vy = 0
        const f = fitted()
        gs.to = f.s; gx.to = f.x; gy.to = f.y
        glide.restart()
    }
    function zoom(factor) {
        follow = false
        const s = clampScale(world.scale * factor)
        const cx = width / 2, cy = height / 2
        gs.to = s
        gx.to = cx - (cx - world.x) * s / world.scale
        gy.to = cy - (cy - world.y) * s / world.scale
        glide.restart()
    }
    function letGo() { follow = false; glide.stop() }
    // Where a point on screen (scene coordinates) is in the world.
    function toWorld(scene) { return world.mapFromItem(null, scene.x, scene.y) }

    onBoundsChanged: if (follow) fit()
    onWidthChanged: if (follow) fitLater.restart()
    onHeightChanged: if (follow) fitLater.restart()
    Timer { id: fitLater; interval: 16; onTriggered: port.fit() }

    ParallelAnimation {
        id: glide
        NumberAnimation { id: gs; target: world; property: "scale"; duration: Style.motion ? Style.gentle : 0; easing.type: Easing.OutCubic }
        NumberAnimation { id: gx; target: world; property: "x"; duration: Style.motion ? Style.gentle : 0; easing.type: Easing.OutCubic }
        NumberAnimation { id: gy; target: world; property: "y"; duration: Style.motion ? Style.gentle : 0; easing.type: Easing.OutCubic }
    }

    Item {
        id: world
        transformOrigin: Item.TopLeft
        onScaleChanged: {
            if (scale < port.minScale) scale = port.minScale
            else if (scale > port.maxScale) scale = port.maxScale
        }
    }

    DragHandler {
        id: pan
        target: world
        cursorShape: active ? Qt.ClosedHandCursor : Qt.ArrowCursor
        onActiveChanged: {
            if (active) {
                port.letGo()
                port.vx = port.vy = 0
            } else if (Style.motion) {
                port.vx = centroid.velocity.x
                port.vy = centroid.velocity.y
            }
        }
    }
    // Momentum: the surface slides on after a flick and slows to a stop.
    FrameAnimation {
        running: !pan.active && Math.abs(port.vx) + Math.abs(port.vy) > 8
        onTriggered: {
            const dt = Math.min(frameTime, 0.05)
            world.x += port.vx * dt
            world.y += port.vy * dt
            const k = Math.pow(0.03, dt)
            port.vx *= k
            port.vy *= k
        }
    }
    TapHandler {
        onTapped: eventPoint => {
            const p = world.mapFromItem(port, eventPoint.position.x, eventPoint.position.y)
            port.tapped(p.x, p.y)
        }
    }
    WheelHandler {
        target: world
        property: "scale"
        targetTransformAroundCursor: true
        acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
        onWheel: port.letGo()
    }
    PinchHandler {
        target: world
        minimumScale: port.minScale
        maximumScale: port.maxScale
        onActiveChanged: if (active) port.letGo()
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
                onClicked: modelData[2] ? port.zoom(modelData[2]) : port.refit()
            }
        }
    }
}
