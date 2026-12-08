import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import CymtX

// One thing to play from somewhere other than the music folders: a station,
// an episode, a server's album or song. Every text here comes from the
// network, so every Text is plain.
Item {
    id: row
    property string title
    property string subtitle
    property string detail
    property string coverId
    property bool selected: false
    property bool live: false
    // -1: no star; 0 / 1: not / is a favourite.
    property int starred: -1
    property bool playing: false
    property real progress: -1   // 0..1 for a half-heard episode
    property string glyph: ""    // shown instead of a cover

    signal activated()
    signal starToggled()
    signal menuRequested(real x, real y)
    signal picked()

    implicitHeight: 64
    Accessible.role: Accessible.ListItem
    Accessible.name: row.title + (row.subtitle.length ? ", " + row.subtitle : "")

    Rectangle {
        anchors.fill: parent
        anchors.leftMargin: 16
        anchors.rightMargin: 16
        radius: Style.small
        color: row.selected ? Style.raised : hover.hovered ? Style.hover : "transparent"
        Behavior on color { ColorAnimation { duration: Style.quick; easing.type: Easing.OutCubic } }
    }
    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 28
        anchors.rightMargin: 20
        spacing: 14
        Item {
            Layout.preferredWidth: 44
            Layout.preferredHeight: 44
            CoverArt {
                anchors.fill: parent
                visible: row.glyph.length === 0
                albumId: row.coverId
                title: row.title
                size: 256
            }
            Rectangle {
                anchors.fill: parent
                visible: row.glyph.length > 0
                radius: Style.small
                color: Style.accentWash
                Glyph {
                    anchors.centerIn: parent
                    name: row.glyph
                    color: Style.accentText
                    width: 22
                    height: 22
                }
            }
        }
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 2
            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                Text {
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    text: row.title
                    color: row.playing ? Style.accentText : Style.text
                    font.pixelSize: Style.fontBody
                    font.weight: row.playing ? Font.DemiBold : Font.Normal
                    elide: Text.ElideRight
                }
            }
            Text {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                visible: text.length > 0
                text: row.subtitle
                color: Style.muted
                font.pixelSize: Style.fontSmall + 1
                elide: Text.ElideRight
            }
            Rectangle {
                visible: row.progress > 0
                Layout.preferredWidth: 120
                Layout.preferredHeight: 3
                color: Style.line
                Rectangle {
                    width: parent.width * Math.min(1, row.progress)
                    height: parent.height
                    color: Style.accent
                }
            }
        }
        Rectangle {
            visible: row.live
            Layout.preferredWidth: liveText.implicitWidth + 12
            Layout.preferredHeight: 20
            radius: Style.small
            color: Style.accentWash
            Text {
                id: liveText
                textFormat: Text.PlainText
                anchors.centerIn: parent
                text: qsTr("LIVE")
                color: Style.accentText
                font.pixelSize: Style.fontSmall
                font.family: Style.mono
            }
        }
        Text {
            textFormat: Text.PlainText
            visible: text.length > 0
            text: row.detail
            color: Style.faint
            font.pixelSize: Style.fontSmall
            font.features: { "tnum": 1 }
        }
        IconButton {
            visible: row.starred >= 0
            glyph: row.starred === 1 ? "star" : "star-outline"
            tip: row.starred === 1 ? qsTr("Remove from favourites") : qsTr("Add to favourites")
            glyphSize: 18
            opacity: row.starred === 1 || hover.hovered || row.selected ? 1 : 0
            onClicked: row.starToggled()
        }
        IconButton {
            glyph: "play"
            tip: qsTr("Play")
            glyphSize: 18
            opacity: hover.hovered || row.selected ? 1 : 0
            onClicked: row.activated()
        }
    }
    HoverHandler { id: hover }
    TapHandler {
        acceptedButtons: Qt.LeftButton
        onTapped: row.picked()
        onDoubleTapped: row.activated()
    }
    TapHandler {
        acceptedButtons: Qt.RightButton
        onTapped: (point) => row.menuRequested(point.position.x, point.position.y)
    }
}
