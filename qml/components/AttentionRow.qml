// A finding that needs a look: a level bar, what (with the value), why (the threshold it crossed) and where it is
// explained; the whole row opens that page
import QtQuick
import QtQuick.Layouts
import HXTop

Item {
    id: r
    property string level: "high"
    property string title
    property string why
    property string target
    property string targetTitle
    signal open()
    implicitHeight: 54
    Rectangle { anchors.fill: parent; radius: Theme.radiusSm; color: hover.hovered ? Theme.surfaceHi : "transparent" }
    Rectangle { x: 0; y: 9; width: 3; height: parent.height - 18; radius: 2; color: Theme.levelColor(r.level) }
    RowLayout {
        anchors { fill: parent; leftMargin: 14; rightMargin: 10 }
        spacing: 12
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 2
            Text { text: r.title; color: Theme.levelRank(r.level) >= 2 ? Theme.levelColor(r.level) : Theme.text; font.pixelSize: 14; font.bold: true; elide: Text.ElideRight; Layout.fillWidth: true }
            Text { text: r.why; color: Theme.textFaint; font.pixelSize: 12; elide: Text.ElideRight; Layout.fillWidth: true }
        }
        Text {
            text: r.targetTitle + " ›"
            color: hover.hovered ? Theme.pinkInk : Theme.textDim
            font.pixelSize: 12
            font.bold: true
        }
    }
    HoverHandler { id: hover; cursorShape: Qt.PointingHandCursor }
    TapHandler { onTapped: r.open() }
}
