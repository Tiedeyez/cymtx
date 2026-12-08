import QtQuick
import QtQuick.Controls
import CymtX

// The library as a word cloud of artists, each name as big as the number of
// songs it has; the most played glow in the accent. Click a name to search
// for that artist.
Item {
    id: root
    property var items: []
    signal searchFor(string text)

    readonly property int maxWords: 300
    readonly property int smallest: 14
    readonly property int largest: 72
    property var words: []
    property real worldW: 1
    property real worldH: 1
    onItemsChanged: build()
    Component.onCompleted: build()

    TextMetrics { id: metrics; font.weight: Font.Bold }

    function build() {
        const by = {}
        for (const it of items)
            for (const k of Style.credited(it.artist)) {
                const w = by[k] || (by[k] = { name: k, songs: 0, albums: 0, plays: 0 })
                w.songs += it.tracks; w.albums += 1; w.plays += it.plays
            }
        let list = Object.values(by).sort((a, b) => b.songs - a.songs).slice(0, maxWords)
        if (!list.length) { words = []; return }
        const hi = list[0].songs, lo = list[list.length - 1].songs
        const playsRank = list.map(w => w.plays).sort((a, b) => b - a)
        const hotPlays = Math.max(1, playsRank[Math.min(playsRank.length - 1, Math.floor(list.length * 0.15))])

        // Biggest first, each along a spiral from the centre to the first
        // spot where it overlaps nothing.
        const placed = []
        for (const w of list) {
            const f = hi > lo ? Math.sqrt((w.songs - lo) / (hi - lo)) : 1
            w.size = Math.round(smallest + (largest - smallest) * f)
            metrics.font.pixelSize = w.size
            metrics.text = Style.artistName(w.name)
            w.w = metrics.advanceWidth + w.size * 0.5
            w.h = w.size * 1.3
            w.hot = w.plays > 0 && w.plays >= hotPlays
            for (let t = 0; ; t += 0.08) {
                const r = 4 * t
                const x = 1.7 * r * Math.cos(t) - w.w / 2, y = r * Math.sin(t) - w.h / 2
                if (placed.every(p => x + w.w <= p.x || p.x + p.w <= x || y + w.h <= p.y || p.y + p.h <= y)) {
                    w.x = x; w.y = y; break
                }
            }
            placed.push(w)
        }
        let x0 = Infinity, y0 = Infinity, x1 = -Infinity, y1 = -Infinity
        for (const p of placed) {
            x0 = Math.min(x0, p.x); y0 = Math.min(y0, p.y)
            x1 = Math.max(x1, p.x + p.w); y1 = Math.max(y1, p.y + p.h)
        }
        for (const p of placed) { p.x -= x0 - 24; p.y -= y0 - 24 }
        worldW = x1 - x0 + 48
        worldH = y1 - y0 + 48
        words = placed
    }

    MapViewport {
        anchors.fill: parent
        worldWidth: root.worldW
        worldHeight: root.worldH
        maxScale: 2

        Repeater {
            model: root.words
            delegate: Text {
                id: word
                required property var modelData
                required property int index
                x: modelData.x
                y: modelData.y
                width: modelData.w
                height: modelData.h
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
                textFormat: Text.PlainText
                text: Style.artistName(modelData.name)
                font.pixelSize: modelData.size
                font.weight: Font.Bold
                color: lit ? Style.accent : modelData.hot ? Style.accentText : index % 3 === 2 ? Style.muted : Style.text
                activeFocusOnTab: true
                readonly property bool lit: wordHover.hovered || activeFocus
                scale: lit && Style.motion ? 1.08 : 1
                Behavior on scale { NumberAnimation { duration: Style.quick; easing.type: Easing.OutCubic } }
                // Words settle in from the middle, biggest first.
                opacity: 0
                Component.onCompleted: arrive.start()
                NumberAnimation {
                    id: arrive
                    target: word
                    property: "opacity"
                    to: 1
                    duration: Style.motion ? Style.gentle : 0
                    easing.type: Easing.OutCubic
                    Component.onCompleted: if (Style.motion) arrive.duration = Style.gentle + Math.min(word.index, 60) * 12
                }
                ToolTip.visible: lit
                ToolTip.delay: 250
                ToolTip.text: qsTr("%n albums", "", modelData.albums) + " · " + qsTr("%n songs", "", modelData.songs)
                              + (modelData.plays > 0 ? " · " + qsTr("%n plays", "", modelData.plays) : "")
                HoverHandler { id: wordHover; cursorShape: Qt.PointingHandCursor }
                TapHandler { onTapped: root.searchFor(word.modelData.name) }
                Keys.onReturnPressed: root.searchFor(modelData.name)
                Keys.onEnterPressed: root.searchFor(modelData.name)
                Accessible.role: Accessible.Button
                Accessible.name: text + ", " + qsTr("%n songs", "", modelData.songs)
            }
        }
    }
}
