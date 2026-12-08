import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import CymtX

// Internet radio: the community directory at radio-browser.info, searchable
// by name, genre and country, with favourites and the stations played last.
FocusScope {
    id: root
    property string tag: ""
    property string country: ""
    readonly property bool filtering: search.text.length > 0 || tag.length > 0 || country.length > 0

    // Favourites and recent stations above the directory's list, as one
    // list with section headers.
    readonly property var rows: {
        const out = []
        if (!filtering) {
            for (const s of radio.favourites) out.push(Object.assign({ section: qsTr("Favourites") }, s))
            for (const s of radio.recent) {
                if (!radio.isFavourite(s.uuid)) out.push(Object.assign({ section: qsTr("Played lately") }, s))
            }
        }
        const heading = filtering ? qsTr("Stations") : qsTr("Popular now")
        for (const s of radio.stations) out.push(Object.assign({ section: heading }, s))
        return out
    }

    function runSearch() { radio.search(search.text, root.tag, root.country) }

    onVisibleChanged: if (visible && radio.stations.length === 0 && !radio.busy) { radio.loadPopular(); radio.loadFilters() }
    Component.onCompleted: if (visible) { radio.loadPopular(); radio.loadFilters() }

    Timer { id: typing; interval: 350; onTriggered: root.runSearch() }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        ScrambleText {
            Layout.margins: 24
            Layout.bottomMargin: 4
            target: qsTr("Radio")
            color: Style.text
            font.pixelSize: Style.fontTitle
            font.weight: Font.Bold
        }
        Text {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            Layout.leftMargin: 24
            Layout.rightMargin: 24
            Layout.bottomMargin: 12
            text: qsTr("Live stations from the community directory at radio-browser.info. Song titles show when a station sends them.")
            color: Style.faint
            font.pixelSize: Style.fontSmall
            wrapMode: Text.Wrap
        }
        // Around the world: a station from a different country every stop.
        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: 24
            Layout.rightMargin: 24
            Layout.bottomMargin: 12
            spacing: 12
            AccentButton {
                text: radio.traveling ? qsTr("Stop travelling") : qsTr("Travel around the world")
                Accessible.description: qsTr("Plays a well-loved station from a different country at every stop")
                onClicked: radio.travel(!radio.traveling)
            }
            ComboBox {
                id: stopBox
                Layout.preferredWidth: 200
                readonly property var minutes: [5, 10, 20, 30, 0]
                model: [qsTr("5 minutes a stop"), qsTr("10 minutes a stop"), qsTr("20 minutes a stop"),
                        qsTr("30 minutes a stop"), qsTr("Until I skip")]
                currentIndex: Math.max(0, minutes.indexOf(radio.travelMinutes))
                onActivated: i => radio.travelMinutes = minutes[i]
                focusPolicy: Qt.NoFocus
                Material.roundedScale: Style.radius
                Accessible.name: qsTr("How long each stop lasts")
            }
            Text {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                text: radio.traveling ? (radio.travelPlace.length ? qsTr("Now in %1. Next skips to another country.").arg(radio.travelPlace)
                                                                  : qsTr("Picking a country…"))
                                      : ""
                color: Style.text
                font.pixelSize: Style.fontBody
                elide: Text.ElideRight
            }
        }
        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: 24
            Layout.rightMargin: 24
            spacing: 12
            TextField {
                id: search
                Layout.fillWidth: true
                placeholderText: qsTr("Search stations")
                selectByMouse: true
                selectionColor: Style.accentFill
                selectedTextColor: Style.accentInk
                Material.accent: Style.accent
                Material.roundedScale: Style.radius
                Accessible.name: qsTr("Search radio stations")
                onTextEdited: typing.restart()
                Keys.onReturnPressed: { typing.stop(); root.runSearch() }
                Keys.onEscapePressed: { text = ""; root.runSearch() }
                Keys.onDownPressed: list.forceActiveFocus()
            }
            ComboBox {
                id: countryBox
                Layout.preferredWidth: 220
                textRole: "label"
                model: [{ label: qsTr("Every country"), code: "" }].concat(
                           radio.countries.map(c => ({ label: c.name, code: c.code })))
                onActivated: i => { root.country = model[i].code; root.runSearch() }
                focusPolicy: Qt.NoFocus
                Material.roundedScale: Style.radius
                Accessible.name: qsTr("Country")
                // Country names come from the directory: plain text only,
                // never the stock label, which reads markup.
                contentItem: Text {
                    textFormat: Text.PlainText
                    leftPadding: 14
                    text: countryBox.displayText
                    color: Style.text
                    font.pixelSize: Style.fontBody
                    verticalAlignment: Text.AlignVCenter
                    elide: Text.ElideRight
                }
                delegate: ItemDelegate {
                    required property var modelData
                    required property int index
                    width: ListView.view ? ListView.view.width : 200
                    highlighted: countryBox.highlightedIndex === index
                    contentItem: Text {
                        textFormat: Text.PlainText
                        text: modelData.label
                        color: Style.text
                        font.pixelSize: Style.fontBody
                        elide: Text.ElideRight
                    }
                }
            }
        }
        Flow {
            Layout.fillWidth: true
            Layout.leftMargin: 24
            Layout.rightMargin: 24
            Layout.topMargin: 10
            Layout.bottomMargin: 8
            spacing: 6
            visible: radio.tags.length > 0
            Repeater {
                model: radio.tags.slice(0, 16)
                delegate: AbstractButton {
                    id: chip
                    required property var modelData
                    readonly property bool on: root.tag === modelData.name
                    implicitWidth: chipText.implicitWidth + 20
                    implicitHeight: 28
                    focusPolicy: Qt.NoFocus
                    onClicked: { root.tag = on ? "" : modelData.name; root.runSearch() }
                    Accessible.name: modelData.name
                    background: Rectangle {
                        radius: Style.small
                        color: chip.on ? Style.accentFill : chip.hovered ? Style.hover : Style.raised
                    }
                    contentItem: Text {
                        id: chipText
                        textFormat: Text.PlainText
                        text: chip.modelData.name
                        color: chip.on ? Style.accentInk : Style.muted
                        font.pixelSize: Style.fontSmall
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                    }
                }
            }
        }
        Text {
            textFormat: Text.PlainText
            Layout.leftMargin: 24
            Layout.rightMargin: 24
            Layout.fillWidth: true
            visible: radio.error.length > 0
            text: radio.error
            color: Style.danger
            font.pixelSize: Style.fontSmall
            wrapMode: Text.Wrap
        }

        ListView {
            id: list
            SmoothWheel { flickable: list }
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            focus: true
            model: root.rows
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: PixelScrollBar {}
            highlightMoveDuration: 0
            section.property: "section"
            section.delegate: Text {
                required property string section
                textFormat: Text.PlainText
                text: section
                leftPadding: 28
                topPadding: 14
                bottomPadding: 6
                color: Style.faint
                font.pixelSize: Style.fontSmall
                font.family: Style.mono
            }
            Keys.onReturnPressed: if (currentIndex >= 0) radio.play(root.rows[currentIndex])
            Keys.onEnterPressed: if (currentIndex >= 0) radio.play(root.rows[currentIndex])
            Keys.onUpPressed: currentIndex > 0 ? decrementCurrentIndex() : search.forceActiveFocus()

            delegate: SourceRow {
                id: station
                required property int index
                required property var modelData
                width: ListView.view.width
                title: modelData.name
                subtitle: [modelData.country, (modelData.tags || []).slice(0, 3).join(", ")].filter(t => t.length).join("  ·  ")
                detail: modelData.bitrate > 0 ? modelData.codec + " " + modelData.bitrate : modelData.codec
                coverId: radio.cover(modelData)
                selected: ListView.isCurrentItem && list.activeFocus
                playing: player.currentPath === "radio:" + modelData.uuid
                starred: radio.favourites.length >= 0 && radio.isFavourite(modelData.uuid) ? 1 : 0
                onPicked: { list.currentIndex = index; list.forceActiveFocus() }
                onActivated: radio.play(modelData)
                onStarToggled: radio.toggleFavourite(modelData)
                onMenuRequested: (x, y) => { menu.station = modelData; menu.popup() }
            }

            EmptyState {
                anchors.centerIn: parent
                visible: list.count === 0
                busy: radio.busy
                headline: radio.busy ? qsTr("Tuning in…") : qsTr("No stations found")
                body: radio.busy ? "" : qsTr("Try another name, genre or country.")
            }
        }
    }

    Menu {
        id: menu
        property var station: ({})
        MenuItem { text: qsTr("Play"); onTriggered: radio.play(menu.station) }
        MenuItem { text: qsTr("Add to queue"); onTriggered: radio.enqueue(menu.station) }
        MenuItem {
            text: radio.isFavourite(menu.station.uuid || "") ? qsTr("Remove from favourites") : qsTr("Add to favourites")
            onTriggered: radio.toggleFavourite(menu.station)
        }
    }
}
