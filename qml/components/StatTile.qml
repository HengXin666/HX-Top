// A label, a big value with its unit, and a quieter line under it
import QtQuick
import QtQuick.Layouts
import HXTop

Item {
    id: t
    property string label
    property string value
    property string unit
    property string sub
    property string tone
    implicitHeight: col.implicitHeight + 24
    ColumnLayout {
        id: col
        anchors { fill: parent; margins: 14 }
        spacing: 4
        Text { text: t.label; color: Theme.textFaint; font.pixelSize: 12; elide: Text.ElideRight; Layout.fillWidth: true }
        Row {
            spacing: 2
            Layout.fillWidth: true
            clip: true
            Text { text: t.value; color: t.tone === "danger" ? Theme.danger : Theme.text; font.pixelSize: 22; font.bold: true; font.family: Theme.monoFamily }
            Text { text: t.unit; color: Theme.textFaint; font.pixelSize: 12; anchors.baseline: parent.children[0].baseline }
        }
        Text {
            text: t.sub
            color: t.tone === "danger" ? Theme.danger : Theme.textFaint
            font.pixelSize: 11
            elide: Text.ElideRight
            Layout.fillWidth: true
        }
    }
}
