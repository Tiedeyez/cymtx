import QtQuick
import QtQuick.Controls
import CymtX

// A row of tabs for the ways a page can show the library. `current` is the
// shown one; picked(index) asks for another.
Row {
    id: tabs
    property var names: []
    property int current: 0
    property string key: ""           // the key that cycles them, for the tip
    signal picked(int index)
    spacing: 2
    Accessible.role: Accessible.PageTabList

    Repeater {
        model: tabs.names
        delegate: Rectangle {
            id: tab
            required property string modelData
            required property int index
            readonly property bool on: tabs.current === index
            width: tabText.implicitWidth + 22
            height: 34
            radius: Style.small
            color: on ? Style.accentFill : tabHover.hovered || activeFocus ? Style.hover : "transparent"
            Behavior on color { ColorAnimation { duration: Style.quick } }
            activeFocusOnTab: true
            Text {
                id: tabText
                anchors.centerIn: parent
                textFormat: Text.PlainText
                text: tab.modelData
                color: tab.on ? Style.accentInk : Style.text
                font.pixelSize: Style.fontBody
                font.weight: tab.on ? Font.Bold : Font.Normal
            }
            HoverHandler { id: tabHover; cursorShape: Qt.PointingHandCursor }
            TapHandler { onTapped: tabs.picked(tab.index) }
            Keys.onReturnPressed: tabs.picked(index)
            Keys.onSpacePressed: tabs.picked(index)
            ToolTip.visible: tabHover.hovered
            ToolTip.delay: 500
            ToolTip.text: tabs.key.length ? qsTr("Show as: %1 (%2)").arg(modelData).arg(tabs.key) : modelData
            Accessible.role: Accessible.PageTab
            Accessible.name: modelData
            Accessible.checked: on
        }
    }
}
