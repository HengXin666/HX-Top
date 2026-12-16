// A label, a big value with its unit, and a quieter line under it; the value takes its level colour (Theme.levelText);
// with `target` set it opens that page when tapped
import QtQuick
import QtQuick.Layouts
import HXTop

Item {
    id: t
    property string label
    property string value
    property string unit
    property string sub
    property string level: "normal"
    property string target
    implicitHeight: col.implicitHeight + 24
    Rectangle { anchors { fill: parent; margins: 4 } radius: Theme.radiusSm; color: Theme.surfaceHi; visible: t.target !== "" && hover.hovered }
    Text { visible: t.target !== ""; text: "›"; color: hover.hovered ? Theme.pinkInk : Theme.textFaint; font.pixelSize: 16; font.bold: true; anchors { right: parent.right; top: parent.top; rightMargin: 12; topMargin: 10 } }
    HoverHandler { id: hover; enabled: t.target !== ""; cursorShape: Qt.PointingHandCursor }
    TapHandler { enabled: t.target !== ""; onTapped: Dialogs.go(t.target) }
    ColumnLayout {
        id: col
        anchors { fill: parent; margins: 14 }
        spacing: 4
        Text { text: t.label; color: Theme.textFaint; font.pixelSize: 12; elide: Text.ElideRight; Layout.fillWidth: true }
        Row {
            spacing: 2
            Layout.fillWidth: true
            clip: true
            Text { text: t.value; color: Theme.levelText(t.level); font.pixelSize: 22; font.bold: true; font.family: Theme.monoFamily }
            Text { text: t.unit; color: Theme.textFaint; font.pixelSize: 12; anchors.baseline: parent.children[0].baseline }
        }
        Text {
            text: t.sub
            color: Theme.levelRank(t.level) >= 2 ? Theme.levelColor(t.level) : Theme.textFaint
            font.pixelSize: 11
            elide: Text.ElideRight
            Layout.fillWidth: true
        }
    }
}
