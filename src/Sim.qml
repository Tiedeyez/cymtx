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
    // How many ticks a slow frame may catch up. Heavy maps keep this low so
    // one slow frame can't make the next slower still.
    property int maxTicks: 4
    property string name: ""          // for CYMTX_PERF logs
    // CYMTX_PERF: frames, mean frame interval and mean JS time a frame,
    // logged every three seconds; and each build's time.
    property int perfFrames: 0
    property real perfInterval: 0
    property real perfJs: 0
    property real perfWorst: 0
    function built(ms) { if (typeof perfLog !== "undefined" && perfLog) console.warn("perf", name, "build", ms, "ms") }
    signal step(real dt)
    signal draw()
    visible: false

    FrameAnimation {
        // A minimised window draws nothing, so nothing needs to move.
        running: sim.awake && sim.shown && sim.Window.visibility !== Window.Minimized
        onRunningChanged: sim.lag = 0
        onTriggered: {
            const timed = typeof perfLog !== "undefined" && perfLog
            const t0 = timed ? Date.now() : 0
            // A slow frame is caught up by at most four ticks, then let go.
            sim.lag = Math.min(sim.lag + frameTime, sim.maxTicks / 60)
            while (sim.lag >= 1 / 60) {
                sim.step(1 / 60)
                sim.lag -= 1 / 60
            }
            sim.draw()
            if (timed) {
                const js = Date.now() - t0
                sim.perfFrames++
                sim.perfInterval += frameTime * 1000
                sim.perfJs += js
                sim.perfWorst = Math.max(sim.perfWorst, frameTime * 1000)
                if (sim.perfInterval > 3000) {
                    console.warn("perf", sim.name, "frames", sim.perfFrames,
                                 "fps", (sim.perfFrames * 1000 / sim.perfInterval).toFixed(1),
                                 "interval", (sim.perfInterval / sim.perfFrames).toFixed(1), "ms",
                                 "worst", sim.perfWorst.toFixed(1), "ms",
                                 "js", (sim.perfJs / sim.perfFrames).toFixed(2), "ms")
                    sim.perfFrames = 0; sim.perfInterval = 0; sim.perfJs = 0; sim.perfWorst = 0
                }
            }
        }
    }
}
