// A modal card over the whole window with the mascot peeking over its top edge
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import HXTop

Popup {
    id: d
    property string kicker
    property string title
    property string mood: "calm"
    default property alias content: body.data
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(520, parent ? parent.width - 80 : 520)
    modal: true
    dim: true
    padding: 0
    topMargin: 60
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
    Overlay.modal: Rectangle { color: Qt.rgba(0, 0, 0, Theme.dark ? 0.55 : 0.35) }
    enter: Transition { NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Theme.durMed } }
    exit: Transition { NumberAnimation { property: "opacity"; from: 1; to: 0; duration: Theme.durFast } }
    background: Rectangle { radius: Theme.radiusLg; color: Theme.sheet; border.color: Theme.line }
    contentItem: Item {
        implicitHeight: col.implicitHeight + 48
        Mascot { mood: d.mood; width: 96; height: 96; anchors { right: parent.right; rightMargin: 24; bottom: parent.top; bottomMargin: -22 } }
        ColumnLayout {
            id: col
            anchors { left: parent.left; right: parent.right; top: parent.top; margins: 24 }
            spacing: 12
            Text { text: d.kicker; color: Theme.textFaint; font.pixelSize: 11; font.letterSpacing: 1.5; visible: text !== "" }
            Text { text: d.title; color: Theme.text; font.pixelSize: 20; font.bold: true; wrapMode: Text.Wrap; Layout.fillWidth: true; Layout.rightMargin: 100 }
            ColumnLayout { id: body; Layout.fillWidth: true; spacing: 10 }
        }
    }
}
