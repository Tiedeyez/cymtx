import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import CymtX

// CymtX on your phone, over your tailnet only when you share it.
FocusScope {
    id: root
    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 24
        spacing: 12
        ScrambleText {
            target: qsTr("Phone remote")
            color: Style.text
            font.pixelSize: Style.fontTitle
            font.weight: Font.Bold
        }
        Text {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            Layout.maximumWidth: 640
            text: qsTr("A small page for your phone: what is playing, play and pause, skip, seek, volume and the queue. It only runs on this computer until you share it to your tailnet (Tailscale, never the open internet), and even then it needs its own secret link and your Tailscale login.")
            color: Style.faint
            font.pixelSize: Style.fontSmall
            wrapMode: Text.Wrap
        }
        RowLayout {
            Layout.maximumWidth: 640
            Text { textFormat: Text.PlainText; Layout.fillWidth: true; text: qsTr("Phone remote"); color: Style.text; font.pixelSize: Style.fontBody }
            Switch {
                checked: phone.enabled
                onToggled: phone.enabled = checked
                Material.accent: Style.accent
                focusPolicy: Qt.NoFocus
                Accessible.name: qsTr("Phone remote")
            }
        }
        Text {
            textFormat: Text.PlainText
            visible: phone.enabled
            Layout.fillWidth: true
            text: phone.shared && phone.phoneLink.length ? qsTr("On your phone (signed in to Tailscale): %1").arg(phone.phoneLink)
                                                         : qsTr("On this computer: %1").arg(phone.link)
            color: Style.accentText
            font.pixelSize: Style.fontSmall
            font.family: Style.mono
            wrapMode: Text.WrapAnywhere
        }
        RowLayout {
            visible: phone.enabled
            spacing: 10
            AccentButton { visible: !phone.shared; text: qsTr("Share to my tailnet"); onClicked: phone.share() }
            Button { visible: phone.shared; flat: true; text: qsTr("Stop sharing"); onClicked: phone.unshare() }
            Button { flat: true; text: qsTr("New link"); onClicked: phone.rotate() }
        }
        Text {
            textFormat: Text.PlainText
            visible: phone.error.length > 0
            Layout.fillWidth: true
            text: phone.error
            color: Style.danger
            font.pixelSize: Style.fontSmall
            wrapMode: Text.Wrap
        }
        Item { Layout.fillHeight: true }
    }
}
