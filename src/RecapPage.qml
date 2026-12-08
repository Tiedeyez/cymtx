import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import CymtX

// Recap: your listening for a month, a quarter, a year or all time, from
// the history CymtX keeps on this computer. Receipts first, then the story.
FocusScope {
    id: root
    property string kind: "month"
    property string key: ""          // empty: the period we are in now
    property int refresh: 0           // bumps to read the history again
    property string note: ""
    readonly property var r: { refresh; return visible ? recap.get(kind, key) : ({}) }

    function fmt(n) { return Number(n || 0).toLocaleString(Qt.locale(translator.language), "f", 0) }
    function day(iso) { return iso ? new Date(iso + "T12:00:00").toLocaleDateString(Qt.locale(translator.language), "dddd d MMMM") : "" }
    function show(k) { kind = k; key = ""; note = "" }

    onVisibleChanged: if (visible) refresh++
    Connections { target: listens; function onRecorded() { if (root.visible) root.refresh++ } }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        RowLayout {
            Layout.fillWidth: true
            Layout.margins: 24
            Layout.bottomMargin: 4
            spacing: 12
            ScrambleText {
                target: qsTr("Recap")
                color: Style.text
                font.pixelSize: Style.fontTitle
                font.weight: Font.Bold
            }
            Item { Layout.fillWidth: true }
            AccentButton {
                text: qsTr("Make a playlist")
                visible: (root.r.songs || []).length > 0
                implicitHeight: Style.target
                onClicked: {
                    const paths = recap.topPaths(root.kind, root.r.key)
                    if (paths.length) {
                        playlists.create(qsTr("Recap · %1").arg(root.r.label), paths)
                        root.note = qsTr("Made the playlist “Recap · %1” with your %n top songs.", "", paths.length).arg(root.r.label)
                    }
                }
            }
            Button {
                flat: true
                text: qsTr("Save as image")
                visible: root.r.eligible === true
                onClicked: {
                    const file = recap.imagePath(root.r.key)
                    sheet.grabToImage(result => {
                        root.note = result.saveToFile(file) ? qsTr("Saved to %1").arg(file) : qsTr("Couldn't save the image.")
                    })
                }
            }
            Button {
                flat: true
                text: qsTr("History…")
                onClicked: historyMenu.popup()
                Menu {
                    id: historyMenu
                    MenuItem {
                        text: listens.paused ? qsTr("Resume listening history") : qsTr("Pause listening history")
                        onTriggered: listens.paused = !listens.paused
                    }
                    MenuItem {
                        text: qsTr("Forget %1").arg(root.r.label || "")
                        enabled: root.kind !== "all"
                        onTriggered: forgetDialog.open()
                    }
                    MenuItem { text: qsTr("Forget all listening history"); onTriggered: { forgetDialog.all = true; forgetDialog.open() } }
                }
            }
        }
        Text {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            Layout.leftMargin: 24
            Layout.rightMargin: 24
            text: listens.paused ? qsTr("Listening history is paused: nothing you play is written down until you resume it.")
                                 : qsTr("Worked out on this computer from your listening history, which never leaves it.")
            color: listens.paused ? Style.accentText : Style.faint
            font.pixelSize: Style.fontSmall
            wrapMode: Text.Wrap
        }

        // Which period.
        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: 24
            Layout.rightMargin: 24
            Layout.topMargin: 12
            spacing: 6
            Repeater {
                model: [["month", qsTr("Month")], ["quarter", qsTr("Quarter")], ["year", qsTr("Year")], ["all", qsTr("All time")]]
                delegate: AbstractButton {
                    id: periodButton
                    required property var modelData
                    readonly property bool chosen: root.kind === modelData[0]
                    implicitWidth: periodLabel.implicitWidth + 28
                    implicitHeight: Style.target
                    hoverEnabled: true
                    focusPolicy: Qt.TabFocus
                    Accessible.name: modelData[1]
                    Accessible.checkable: true
                    Accessible.checked: chosen
                    onClicked: root.show(modelData[0])
                    background: Rectangle {
                        radius: Style.small
                        color: periodButton.chosen ? Style.accentFill : periodButton.hovered ? Style.hover : "transparent"
                        border.width: periodButton.visualFocus ? 2 : 0
                        border.color: Style.accent
                    }
                    contentItem: Text {
                        id: periodLabel
                        textFormat: Text.PlainText
                        text: periodButton.modelData[1]
                        color: periodButton.chosen ? Style.accentInk : Style.text
                        font.pixelSize: Style.fontBody
                        font.weight: periodButton.chosen ? Font.DemiBold : Font.Normal
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                    }
                }
            }
            Item { Layout.preferredWidth: 16 }
            IconButton {
                glyph: "previous"
                enabled: !!root.r.previous
                Accessible.name: qsTr("Earlier")
                onClicked: { root.key = root.r.previous; root.note = "" }
            }
            Text {
                textFormat: Text.PlainText
                text: (root.r.label || "") + (root.r.complete === false && root.kind !== "all" ? qsTr(" (so far)") : "")
                color: Style.text
                font.pixelSize: Style.fontLarge
                font.weight: Font.DemiBold
            }
            IconButton {
                glyph: "next"
                enabled: !!root.r.next
                Accessible.name: qsTr("Later")
                onClicked: { root.key = root.r.next; root.note = "" }
            }
            Item { Layout.fillWidth: true }
            Text {
                textFormat: Text.PlainText
                text: root.note
                color: Style.muted
                font.pixelSize: Style.fontSmall
                elide: Text.ElideMiddle
                Layout.maximumWidth: 420
            }
        }

        Flickable {
            id: flick
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.topMargin: 12
            clip: true
            contentHeight: sheet.height + 48
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar {}

            Rectangle {
                id: sheet
                x: 24
                width: flick.width - 48
                height: body.implicitHeight + 48
                color: Style.window
                radius: Style.radius

                ColumnLayout {
                    id: body
                    x: 24; y: 24
                    width: parent.width - 48
                    spacing: 16

                    // Not enough yet.
                    Tile {
                        visible: root.r.eligible === false
                        Layout.fillWidth: true
                        ColumnLayout {
                            width: parent.width
                            spacing: 6
                            Big { text: qsTr("Not enough listening yet") }
                            Small {
                                text: qsTr("A recap starts at an hour of listening. %1 so far: %2 minutes.")
                                          .arg(root.r.label || "").arg(root.fmt(root.r.minutes))
                            }
                        }
                    }

                    // Receipts and persona.
                    RowLayout {
                        visible: root.r.eligible === true
                        Layout.fillWidth: true
                        spacing: 16
                        Tile {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            Layout.preferredWidth: 3
                            ColumnLayout {
                                width: parent.width
                                spacing: 2
                                Small { text: qsTr("Minutes listened") }
                                Text {
                                    textFormat: Text.PlainText
                                    text: root.fmt(root.r.minutes)
                                    color: Style.accentText
                                    font.pixelSize: 56
                                    font.weight: Font.Black
                                    font.family: Style.mono
                                }
                                Small {
                                    text: [qsTr("%n plays", "", root.r.plays || 0), qsTr("%n days", "", root.r.days || 0),
                                           root.r.streak > 1 ? qsTr("%n days in a row at best", "", root.r.streak) : ""]
                                          .filter(s => s.length).join(" · ")
                                }
                                Small {
                                    visible: root.r.change !== undefined
                                    text: root.r.change >= 0 ? qsTr("%1% more than %2").arg(root.r.change).arg(root.r.previousLabel)
                                                             : qsTr("%1% less than %2").arg(-root.r.change).arg(root.r.previousLabel)
                                }
                            }
                        }
                        Tile {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            Layout.preferredWidth: 2
                            accent: true
                            ColumnLayout {
                                width: parent.width
                                spacing: 4
                                Small { text: qsTr("Your listening persona"); color: Style.accentInk; opacity: 0.8 }
                                Text {
                                    textFormat: Text.PlainText
                                    text: root.r.persona ? root.r.persona.name : ""
                                    color: Style.accentInk
                                    font.pixelSize: 34
                                    font.weight: Font.Black
                                    wrapMode: Text.Wrap
                                    Layout.fillWidth: true
                                }
                                Small { text: root.r.persona ? root.r.persona.why : ""; color: Style.accentInk }
                            }
                        }
                    }

                    // Top songs, artists, albums.
                    RowLayout {
                        visible: root.r.eligible === true
                        Layout.fillWidth: true
                        spacing: 16
                        TopList { title: qsTr("Top songs"); items: root.r.songs || [] }
                        TopList { title: qsTr("Top artists"); items: root.r.artists || [] }
                        TopList { title: qsTr("Top albums"); items: root.r.albums || [] }
                    }

                    // Moments.
                    GridLayout {
                        visible: root.r.eligible === true
                        Layout.fillWidth: true
                        columns: 3
                        columnSpacing: 16
                        rowSpacing: 16
                        Fact {
                            visible: !!root.r.intro
                            label: qsTr("The first song")
                            value: root.r.intro ? root.r.intro.title : ""
                            detail: root.r.intro ? [root.r.intro.artist, root.day(root.r.intro.date)].filter(s => s).join(" · ") : ""
                        }
                        Fact {
                            visible: !!root.r.peakDay
                            label: qsTr("Your biggest day")
                            value: root.r.peakDay ? root.day(root.r.peakDay.date) : ""
                            detail: root.r.peakDay ? qsTr("%n minutes", "", root.r.peakDay.minutes)
                                                     + (root.r.peakDay.song ? qsTr(", mostly %1").arg(root.r.peakDay.song.title) : "") : ""
                        }
                        Fact {
                            visible: !!root.r.onRepeat
                            label: qsTr("On repeat")
                            value: root.r.onRepeat ? root.r.onRepeat.title : ""
                            detail: root.r.onRepeat ? qsTr("%n times on %1", "", root.r.onRepeat.plays).arg(root.day(root.r.onRepeat.date)) : ""
                        }
                        Fact {
                            visible: root.r.discoveries && root.r.discoveries.count > 0
                            label: qsTr("New to you")
                            value: root.r.discoveries ? qsTr("%n artists", "", root.r.discoveries.count) : ""
                            detail: root.r.discoveries && root.r.discoveries.artists.length
                                    ? qsTr("Most played: %1").arg(root.r.discoveries.artists[0].name) : ""
                        }
                        Fact {
                            visible: (root.r.tempo || 0) > 0
                            label: qsTr("Your tempo")
                            value: qsTr("%1 BPM").arg(root.r.tempo || 0)
                            detail: qsTr("The average beat of what you played")
                        }
                        Fact {
                            visible: (root.r.genres || []).length > 0
                            label: qsTr("Top genres")
                            value: (root.r.genres || []).length ? root.r.genres[0].name : ""
                            detail: (root.r.genres || []).slice(0, 4).map(g => g.name + " " + g.share + "%").join(" · ")
                        }
                    }

                    // When you listen.
                    Tile {
                        visible: root.r.eligible === true
                        Layout.fillWidth: true
                        ColumnLayout {
                            width: parent.width
                            spacing: 8
                            Small { text: qsTr("When you listen") }
                            Row {
                                id: clockRow
                                Layout.fillWidth: true
                                height: 90
                                spacing: 4
                                readonly property real peak: Math.max(1, ...(root.r.clock || [1]))
                                Repeater {
                                    model: root.r.clock || []
                                    delegate: Item {
                                        required property int modelData
                                        required property int index
                                        width: (clockRow.width - 23 * 4) / 24
                                        height: clockRow.height
                                        Rectangle {
                                            anchors.bottom: parent.bottom
                                            width: parent.width
                                            height: Math.max(2, parent.height * modelData / clockRow.peak)
                                            radius: 2
                                            color: Style.accent
                                            opacity: 0.35 + 0.65 * modelData / clockRow.peak
                                        }
                                        Accessible.name: qsTr("%1:00, %n minutes", "", modelData).arg(index)
                                    }
                                }
                            }
                            RowLayout {
                                Layout.fillWidth: true
                                Repeater {
                                    model: ["0", "6", "12", "18", "23"]
                                    delegate: Text {
                                        required property string modelData
                                        required property int index
                                        textFormat: Text.PlainText
                                        Layout.fillWidth: index < 4
                                        text: modelData + ":00"
                                        color: Style.faint
                                        font.pixelSize: Style.fontSmall
                                        font.family: Style.mono
                                    }
                                }
                            }
                        }
                    }

                    // Radio and podcasts.
                    RowLayout {
                        visible: root.r.eligible === true && ((root.r.radio && root.r.radio.minutes > 0) || (root.r.podcasts && root.r.podcasts.minutes > 0))
                        Layout.fillWidth: true
                        spacing: 16
                        Tile {
                            visible: root.r.radio && root.r.radio.minutes > 0
                            Layout.fillWidth: true
                            Layout.alignment: Qt.AlignTop
                            ColumnLayout {
                                width: parent.width
                                spacing: 6
                                Small { text: qsTr("Radio") }
                                Big {
                                    text: root.r.radio ? (root.r.radio.countryCount > 1
                                                          ? qsTr("%n countries", "", root.r.radio.countryCount)
                                                          : qsTr("%n minutes", "", root.r.radio.minutes)) : ""
                                }
                                Small {
                                    text: root.r.radio ? root.r.radio.countries.map(c => c.name).join(" · ") : ""
                                }
                                Small {
                                    text: root.r.radio && root.r.radio.stations.length
                                          ? qsTr("Most heard: %1").arg(root.r.radio.stations[0].name) : ""
                                }
                            }
                        }
                        Tile {
                            visible: root.r.podcasts && root.r.podcasts.minutes > 0
                            Layout.fillWidth: true
                            Layout.alignment: Qt.AlignTop
                            ColumnLayout {
                                width: parent.width
                                spacing: 6
                                Small { text: qsTr("Podcasts") }
                                Big { text: root.r.podcasts ? qsTr("%n minutes", "", root.r.podcasts.minutes) : "" }
                                Small { text: root.r.podcasts ? root.r.podcasts.shows.map(s => s.name).join(" · ") : "" }
                            }
                        }
                    }

                    Text {
                        visible: root.r.eligible === true
                        textFormat: Text.PlainText
                        Layout.fillWidth: true
                        horizontalAlignment: Text.AlignRight
                        text: "CymtX · " + (root.r.label || "")
                        color: Style.faint
                        font.pixelSize: Style.fontSmall
                        font.family: Style.mono
                    }
                }
            }
        }
    }

    Dialog {
        id: forgetDialog
        property bool all: false
        anchors.centerIn: parent
        modal: true
        title: all ? qsTr("Forget all listening history?") : qsTr("Forget %1?").arg(root.r.label || "")
        standardButtons: Dialog.Cancel | Dialog.Ok
        onClosed: all = false
        onAccepted: {
            const k = all ? "all" : root.r.key
            remoteForget(k)
        }
        Label {
            textFormat: Text.PlainText
            text: qsTr("The listening history for this goes for good, and its recap with it. Play counts in Most played stay.")
            wrapMode: Text.Wrap
            width: 360
        }
    }
    function remoteForget(k) { recap.forget(k); refresh++ }

    // ---- small pieces ----
    component Tile: Rectangle {
        property bool accent: false
        default property alias content: inner.data
        implicitHeight: inner.childrenRect.height + 36
        Layout.preferredHeight: implicitHeight
        radius: Style.radius
        color: accent ? Style.accentFill : Style.raised
        Item {
            id: inner
            x: 18; y: 18
            width: parent.width - 36
            height: childrenRect.height
        }
    }
    component Small: Text {
        textFormat: Text.PlainText
        Layout.fillWidth: true
        color: Style.muted
        font.pixelSize: Style.fontSmall
        wrapMode: Text.Wrap
    }
    component Big: Text {
        textFormat: Text.PlainText
        Layout.fillWidth: true
        color: Style.text
        font.pixelSize: Style.fontLarge + 4
        font.weight: Font.Bold
        wrapMode: Text.Wrap
    }
    component Fact: Tile {
        property string label
        property string value
        property string detail
        Layout.fillWidth: true
        Layout.preferredWidth: 1
        ColumnLayout {
            width: parent.width
            spacing: 3
            Small { text: label }
            Big { text: value; maximumLineCount: 2; elide: Text.ElideRight }
            Small { text: detail; visible: detail.length > 0 }
        }
    }
    component TopList: Tile {
        property string title
        property var items: []
        Layout.fillWidth: true
        Layout.preferredWidth: 1
        Layout.alignment: Qt.AlignTop
        ColumnLayout {
            width: parent.width
            spacing: 8
            Small { text: title }
            Repeater {
                model: items
                delegate: RowLayout {
                    required property var modelData
                    required property int index
                    Layout.fillWidth: true
                    spacing: 10
                    Text {
                        textFormat: Text.PlainText
                        text: String(index + 1)
                        color: index === 0 ? Style.accentText : Style.faint
                        font.pixelSize: Style.fontLarge
                        font.weight: Font.Bold
                        font.family: Style.mono
                        Layout.preferredWidth: 18
                    }
                    CoverArt {
                        albumId: modelData.cover || ""
                        title: modelData.name
                        size: 128
                        Layout.preferredWidth: 40
                        Layout.preferredHeight: 40
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 0
                        Text {
                            textFormat: Text.PlainText
                            Layout.fillWidth: true
                            text: modelData.name
                            color: Style.text
                            font.pixelSize: Style.fontBody
                            font.weight: index === 0 ? Font.Bold : Font.Normal
                            elide: Text.ElideRight
                        }
                        Text {
                            textFormat: Text.PlainText
                            Layout.fillWidth: true
                            text: [modelData.sub || "", qsTr("%n plays", "", modelData.plays)].filter(s => s).join(" · ")
                            color: Style.muted
                            font.pixelSize: Style.fontSmall
                            elide: Text.ElideRight
                        }
                    }
                }
            }
        }
    }
}
