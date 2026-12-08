import QtQuick
import CymtX

// The clock for a library map's physics. It runs fixed 1/60 s ticks while
// the view says something still moves (`awake`) and the map is on screen,
// then stops, so a map at rest costs nothing. Between frames it calls
// step() once per tick and draw() once.
Item {
    id: sim
    property bool awake: false
    property bool shown: true
    property real lag: 0
    signal step(real dt)
    signal draw()
    visible: false

    FrameAnimation {
        // A minimised window draws nothing, so nothing needs to move.
        running: sim.awake && sim.shown && sim.Window.visibility !== Window.Minimized
        onRunningChanged: sim.lag = 0
        onTriggered: {
            // A slow frame is caught up by at most four ticks, then let go.
            sim.lag = Math.min(sim.lag + frameTime, 4 / 60)
            while (sim.lag >= 1 / 60) {
                sim.step(1 / 60)
                sim.lag -= 1 / 60
            }
            sim.draw()
        }
    }
}
