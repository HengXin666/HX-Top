// A list row: name and sub on the left, a value on the right, a thin usage bar under it
import QtQuick
import QtQuick.Layouts
import HXTop
import HxUi as Ui

Item {
    id: r
    property string name
    property string sub
    property string value
    property real frac: -1
    property color tint: Theme.pink
    property var hints: []
    property bool showIcon: false
    // what hovering the row says; the name, value and share by default
    property string tip: name + "  " + value + (frac >= 0 ? "  ·  " + (frac * 100).toFixed(frac < 0.1 ? 1 : 0) + "%" : "") + (sub !== "" ? "\n" + sub : "")
    implicitHeight: 52
    RowLayout {
        anchors { left: parent.left; right: parent.right; top: parent.top; topMargin: 8 }
        spacing: 10
        AppIcon { visible: r.showIcon; hints: r.hints; name: r.name; size: 26 }
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 1
            Text { text: r.name; color: Theme.text; font.pixelSize: 13; font.bold: true; elide: Text.ElideRight; Layout.fillWidth: true }
            Text { text: r.sub; visible: r.sub !== ""; color: Theme.textFaint; font.pixelSize: 11; elide: Text.ElideRight; Layout.fillWidth: true }
        }
        Text { text: r.value; color: Theme.text; font.pixelSize: 13; font.bold: true; font.family: Theme.monoFamily }
    }
    Rectangle {
        visible: r.frac >= 0
        anchors { left: parent.left; right: parent.right; bottom: parent.bottom; bottomMargin: 4; leftMargin: r.showIcon ? 36 : 0 }
        height: 3
        radius: 2
        color: Theme.line
        Rectangle { width: parent.width * Math.min(Math.max(r.frac, 0), 1); height: parent.height; radius: 2; color: r.tint }
    }
    HoverHandler { id: rowHover }
    Ui.Tooltip { shown: rowHover.hovered; delay: 300; text: r.tip }
}
