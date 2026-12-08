import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import CymtX

// Follow another app: Spotify, a browser playing YouTube Music, Apple Music,
// Tidal or SoundCloud, or any player that shows up in the Omarchy bar.
FocusScope {
    id: root
    property bool everything: false
    signal openNowPlaying()

    onVisibleChanged: if (visible) follow.refresh()

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        ScrambleText {
            Layout.margins: 24
            Layout.bottomMargin: 4
            target: qsTr("Follow")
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
            text: qsTr("Show and draw what another app plays: Spotify, YouTube Music, Apple Music, Tidal or SoundCloud in your browser, or any player in the Omarchy bar. That app keeps playing; CymtX only listens to its sound to draw it, and never records, changes or sends it. Play, next and the seek bar steer that app.")
            color: Style.faint
            font.pixelSize: Style.fontSmall
            wrapMode: Text.Wrap
        }

        // Following now
        Rectangle {
            visible: follow.active
            Layout.fillWidth: true
            Layout.leftMargin: 16
            Layout.rightMargin: 16
            Layout.bottomMargin: 10
            implicitHeight: now.implicitHeight + 24
            radius: Style.small
            color: Style.raised
            PixelBrackets { shown: true; arm: 8 }
            RowLayout {
                id: now
                anchors.fill: parent
                anchors.margins: 12
                anchors.leftMargin: 16
                spacing: 14
                CoverArt {
                    Layout.preferredWidth: 52
                    Layout.preferredHeight: 52
                    albumId: player.albumId
                    title: player.title
                    size: 256
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 2
                    Text {
                        textFormat: Text.PlainText
                        Layout.fillWidth: true
                        text: qsTr("Following %1").arg(follow.identity)
                        color: Style.accentText
                        font.pixelSize: Style.fontSmall
                        font.family: Style.mono
                        elide: Text.ElideRight
                    }
                    Text {
                        textFormat: Text.PlainText
                        Layout.fillWidth: true
                        text: [player.title, player.artist].filter(t => t.length).join("  ·  ")
                        color: Style.text
                        font.pixelSize: Style.fontBody
                        elide: Text.ElideRight
                    }
                    Text {
                        textFormat: Text.PlainText
                        Layout.fillWidth: true
                        text: follow.hearing ? (follow.everything ? qsTr("Drawing everything that plays.") : qsTr("Drawing its sound."))
                                             : qsTr("Waiting for it to play…")
                        color: Style.faint
                        font.pixelSize: Style.fontSmall
                    }
                }
                AccentButton { text: qsTr("Show it"); onClicked: root.openNowPlaying() }
                Button { flat: true; text: qsTr("Stop following"); onClicked: follow.stop() }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: 24
            Layout.rightMargin: 24
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 2
                Text { textFormat: Text.PlainText; text: qsTr("Draw everything that plays"); color: Style.text; font.pixelSize: Style.fontBody }
                Text {
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    text: qsTr("For apps whose sound CymtX can't tell apart. Every app's sound is drawn then, not only this one's.")
                    color: Style.faint
                    font.pixelSize: Style.fontSmall
                    wrapMode: Text.Wrap
                }
            }
            Switch {
                checked: root.everything
                onToggled: root.everything = checked
                Material.accent: Style.accent
                focusPolicy: Qt.NoFocus
                Accessible.name: qsTr("Draw everything that plays")
            }
        }

        ListView {
            id: list
            SmoothWheel { flickable: list }
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.topMargin: 8
            clip: true
            focus: true
            model: follow.players
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: PixelScrollBar {}
            highlightMoveDuration: 0
            Keys.onReturnPressed: if (currentIndex >= 0) follow.start(follow.players[currentIndex].service, root.everything)
            delegate: SourceRow {
                required property int index
                required property var modelData
                width: ListView.view.width
                glyph: "follow"
                title: modelData.identity
                subtitle: follow.service === modelData.service ? qsTr("Following") : qsTr("Open")
                playing: follow.service === modelData.service
                selected: ListView.isCurrentItem && list.activeFocus
                onPicked: { list.currentIndex = index; list.forceActiveFocus() }
                onActivated: follow.start(modelData.service, root.everything)
            }
            EmptyState {
                anchors.centerIn: parent
                visible: list.count === 0
                headline: qsTr("No other player is open")
                body: qsTr("Start Spotify, or music in your browser; it shows up here.")
            }
        }
    }
}
