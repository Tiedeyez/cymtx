import QtQuick
import QtQuick.Controls
import CymtX

// The library by year, as a bar chart built of covers: each year's albums
// stack up from the axis, wrapping into a wider bar when a year has more
// than fit the height; albums with no year stand at the end. The covers
// drop in from above, year by year, bounce, tilt and settle on the stack.
// Pick one up and throw it: it springs back to its place. When the window
// or the search changes, covers slide to their new places on springs.
Item {
    id: root
    property var items: []
    signal openAlbum(string albumId)

    readonly property int maxAlbums: 2000
    readonly property int cover: 56
    readonly property int cell: cover + 6
    readonly property int axisRoom: 56
    readonly property real floor: height - axisRoom - 8
    readonly property int rows: Math.max(2, Math.floor((height - axisRoom - 72) / cell))
    property var columns: []
    property var bars: []           // every cover: {item, col, stack, lane}
    property var s: ({ n: 0, items: [], byId: {} })
    onItemsChanged: rebuild.restart()
    onRowsChanged: rebuild.restart()
    Component.onCompleted: build()
    Timer { id: rebuild; interval: 30; onTriggered: root.build() }

    function build() {
        const started = Date.now()
        rebuild_()
        clock.built(Date.now() - started)
    }
    function rebuild_() {
        if (height <= 0) return
        const by = {}
        let lo = 9999, hi = 0
        for (const it of items.slice(0, maxAlbums)) {
            (by[it.year] || (by[it.year] = [])).push(it)
            if (it.year > 0) { lo = Math.min(lo, it.year); hi = Math.max(hi, it.year) }
        }
        const cols = [], list = []
        let x = 24
        const add = (year, albums) => {
            albums = albums || []
            albums.sort((a, b) => a.artist.localeCompare(b.artist) || a.title.localeCompare(b.title))
            const wide = Math.max(1, Math.ceil(albums.length / rows))
            const w = albums.length ? wide * cell + 10 : 18
            const c = cols.length
            cols.push({ year: year, count: albums.length, x: x, w: w, high: Math.min(rows, albums.length) })
            albums.forEach((a, i) => list.push({ item: a, col: c, tx: x + 5 + Math.floor(i / rows) * cell,
                                                 ty: floor - (i % rows + 1) * cell + 6, stack: i % rows }))
            x += w
        }
        if (hi > 0)
            for (let y = lo; y <= hi; ++y) add(y, by[y])
        if (by[0] && by[0].length) { x += 24; add(0, by[0]) }

        // Carry each cover's motion over by album, so a cover already on
        // screen slides to its new place; a new one drops in.
        const old = s.byId, first = s.n === 0
        const n = list.length
        const st = {
            n: n, items: [], byId: {}, held: -1, hx: 0, hy: 0,
            x: new Float64Array(n), y: new Float64Array(n), vx: new Float64Array(n), vy: new Float64Array(n),
            tx: new Float64Array(n), ty: new Float64Array(n), r: new Float64Array(n), vr: new Float64Array(n),
            wait: new Float64Array(n), falling: new Uint8Array(n)
        }
        list.forEach((b, i) => {
            st.tx[i] = b.tx; st.ty[i] = b.ty
            st.byId[b.item.albumId] = i
            const o = old[b.item.albumId]
            if (o !== undefined && !first) {
                st.x[i] = o.x; st.y[i] = o.y; st.vx[i] = o.vx; st.vy[i] = o.vy; st.r[i] = o.r
            } else if (Style.motion) {
                // From above the top, the left years first, each bar from the bottom.
                st.x[i] = b.tx
                st.y[i] = b.ty - floor - 120 - (b.stack * 37 % 90)
                st.wait[i] = b.col * 0.03 + b.stack * 0.045
                st.falling[i] = 1
                st.r[i] = ((i * 7919) % 25) - 12
            } else {
                st.x[i] = b.tx; st.y[i] = b.ty
            }
        })
        bars = []       // fresh delegates, registered with the new state
        s = st
        columns = cols
        bars = list
        flick.contentWidth = x + 24
        draw()
        clock.awake = Style.motion
    }

    // Falling covers drop under gravity and bounce off their place in the
    // stack, losing two thirds of their speed each time; everything else is
    // a spring to its place. The tilt is a spring to upright, kicked by
    // each bounce.
    function step(st, dt) {
        const g = 3200, k = 170, c = 17
        let moving = false
        for (let i = 0; i < st.n; ++i) {
            if (i === st.held) {
                st.vx[i] = (st.hx - st.x[i]) / dt; st.vy[i] = (st.hy - st.y[i]) / dt
                st.x[i] = st.hx; st.y[i] = st.hy
                st.vr[i] += (st.vx[i] * 0.02 - st.r[i] * 30 - st.vr[i] * 6) * dt
                st.r[i] += st.vr[i] * dt
                moving = true
                continue
            }
            if (st.wait[i] > 0) { st.wait[i] -= dt; moving = true; continue }
            if (st.falling[i]) {
                st.vy[i] += g * dt
                st.y[i] += st.vy[i] * dt
                if (st.y[i] >= st.ty[i]) {
                    st.y[i] = st.ty[i]
                    if (st.vy[i] > 160) {
                        st.vy[i] = -st.vy[i] * 0.32
                        st.vr[i] += (i % 2 ? 1 : -1) * st.vy[i] * 0.12
                    } else {
                        st.vy[i] = 0
                        st.falling[i] = 0
                    }
                }
            } else {
                st.vx[i] += (k * (st.tx[i] - st.x[i]) - c * st.vx[i]) * dt
                st.vy[i] += (k * (st.ty[i] - st.y[i]) - c * st.vy[i]) * dt
                st.x[i] += st.vx[i] * dt
                st.y[i] += st.vy[i] * dt
            }
            st.vr[i] += (-st.r[i] * 140 - st.vr[i] * 9) * dt
            st.r[i] += st.vr[i] * dt
            if (st.falling[i] || Math.abs(st.tx[i] - st.x[i]) + Math.abs(st.ty[i] - st.y[i]) > 0.3
                    || Math.abs(st.vx[i]) + Math.abs(st.vy[i]) > 3 || Math.abs(st.r[i]) + Math.abs(st.vr[i]) > 0.2)
                moving = true
            else {
                st.x[i] = st.tx[i]; st.y[i] = st.ty[i]; st.r[i] = 0
                st.vx[i] = st.vy[i] = st.vr[i] = 0
            }
        }
        return moving
    }

    function draw() {
        const st = s
        const keep = {}
        for (let i = 0; i < st.n; ++i) {
            const it = st.items[i]
            if (it) { it.x = st.x[i]; it.y = st.y[i]; it.rotation = st.r[i] }
            keep[bars[i] ? bars[i].item.albumId : i] = { x: st.x[i], y: st.y[i], vx: st.vx[i], vy: st.vy[i], r: st.r[i] }
        }
        st.byId = keep
    }

    Sim {
        id: clock
        name: "timeline"
        shown: root.visible
        onStep: dt => { awake = root.step(root.s, dt) }
        onDraw: root.draw()
    }

    Flickable {
        id: flick
        anchors.fill: parent
        clip: true
        flickableDirection: Flickable.HorizontalFlick
        // Covers can be picked up, so the view pans by its own handler below
        // (empty space), the wheel and the scroll bar, not by flicking.
        interactive: false
        contentHeight: height
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.horizontal: ScrollBar { policy: ScrollBar.AsNeeded }

        // The axis.
        Rectangle {
            x: 16
            y: root.floor + 8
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
                // Labels every year with albums, and each fifth year between.
                Text {
                    visible: column.modelData.count > 0 || column.modelData.year % 5 === 0
                    anchors.horizontalCenter: parent.horizontalCenter
                    y: root.floor + 18
                    textFormat: Text.PlainText
                    text: column.modelData.year > 0 ? column.modelData.year : qsTr("No year")
                    color: column.modelData.count > 0 ? Style.text : Style.faint
                    font.pixelSize: column.modelData.count > 0 ? Style.fontBody : Style.fontSmall
                    font.weight: column.modelData.count > 0 ? Font.DemiBold : Font.Normal
                    rotation: column.modelData.count > 0 && column.width < 44 ? -45 : 0
                }
                Rectangle {
                    visible: column.modelData.count === 0 && column.modelData.year % 5 === 0
                    anchors.horizontalCenter: parent.horizontalCenter
                    y: root.floor + 4
                    width: 2
                    height: 8
                    color: Style.line
                }
                // How many, over the bar.
                Text {
                    visible: column.modelData.count > 0
                    anchors.horizontalCenter: parent.horizontalCenter
                    y: root.floor - column.modelData.high * root.cell - 24
                    textFormat: Text.PlainText
                    text: column.modelData.count
                    color: Style.accentText
                    font.pixelSize: Style.fontBody
                    font.weight: Font.Bold
                }
            }
        }

        Repeater {
            model: root.bars
            delegate: AlbumDot {
                id: bar
                required property var modelData
                required property int index
                Component.onCompleted: root.s.items[index] = bar
                width: root.cover
                height: root.cover
                z: dragging ? 10 : 1
                coverSize: 128
                draggable: true
                albumId: modelData.item.albumId
                title: modelData.item.title
                artist: modelData.item.artist
                detail: qsTr("%n songs", "", modelData.item.tracks)
                onOpened: id => root.openAlbum(id)
                onHeld: {
                    const st = root.s
                    st.held = index; st.hx = st.x[index]; st.hy = st.y[index]
                    st.falling[index] = 0; st.wait[index] = 0
                    clock.awake = true
                }
                onPulled: scene => {
                    const p = flick.contentItem.mapFromItem(null, scene.x, scene.y)
                    root.s.hx = p.x - root.cover / 2
                    root.s.hy = p.y - root.cover / 2
                }
                onDropped: v => {
                    const st = root.s
                    st.held = -1
                    st.vx[index] = v.x; st.vy[index] = v.y
                    clock.awake = true
                }
            }
        }
    }
    DragHandler {
        id: pan
        target: null
        property real from: 0
        cursorShape: active ? Qt.ClosedHandCursor : Qt.ArrowCursor
        onActiveChanged: if (active) from = flick.contentX
        onTranslationChanged: if (active)
            flick.contentX = Math.max(0, Math.min(flick.contentWidth - flick.width, from - translation.x))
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
