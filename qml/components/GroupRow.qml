// A row of the Origins and Apps pages: a section title, or a group with its memory, cores and an end button
import QtQuick
import QtQuick.Layouts
import HXTop

Item {
    id: r
    property var data_: ({})
    property bool canEnd: true
    readonly property bool section: data_.type === "section"
    implicitHeight: section ? 54 : data_.type === "empty" ? 36 : 52
    Rectangle { visible: !r.section; anchors { left: parent.left; right: parent.right; bottom: parent.bottom; leftMargin: 14; rightMargin: 14 } height: 1; color: Theme.line }
    RowLayout {
        visible: r.section
        anchors { left: parent.left; right: parent.right; bottom: parent.bottom; leftMargin: 14; rightMargin: 14; bottomMargin: 8 }
        Text { text: r.data_.name || ""; color: Theme.text; font.pixelSize: 15; font.bold: true }
        Text { text: r.data_.sub || ""; color: Theme.textFaint; font.pixelSize: 12; Layout.fillWidth: true; elide: Text.ElideRight }
    }
    Text { visible: r.data_.type === "empty"; anchors { left: parent.left; leftMargin: 18; verticalCenter: parent.verticalCenter } text: r.data_.name || ""; color: Theme.textFaint; font.pixelSize: 12 }
    RowLayout {
        visible: !r.section && r.data_.type !== "empty"
        anchors { fill: parent; leftMargin: 18; rightMargin: 18 }
        spacing: 12
        AppIcon { hints: r.data_.hints || []; name: r.data_.name || ""; size: 28 }
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 2
            Text { text: r.data_.name || ""; color: Theme.text; font.pixelSize: 13; font.bold: true; elide: Text.ElideRight; Layout.fillWidth: true }
            Text { text: r.data_.sub || ""; color: Theme.textFaint; font.pixelSize: 11; elide: Text.ElideRight; Layout.fillWidth: true }
        }
        Text { text: r.data_.cores || ""; color: Theme.textDim; font.pixelSize: 12; font.family: Theme.monoFamily; Layout.preferredWidth: 70; horizontalAlignment: Text.AlignRight }
        Text { text: Theme.bytes((r.data_.mem || 0) + (r.data_.type === "app" ? (r.data_.swap || 0) : 0)); color: Theme.text; font.pixelSize: 13; font.bold: true; font.family: Theme.monoFamily; Layout.preferredWidth: 80; horizontalAlignment: Text.AlignRight }
        HxButton {
            visible: r.canEnd && (r.data_.endable || 0) > 0
            implicitHeight: 30
            text: "结束"
            onClicked: Dialogs.confirmEnd(Hx.groupPids(r.data_.groupId), "")
        }
    }
}
