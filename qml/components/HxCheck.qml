// Our own check box: state "none", "some" (a bar: part of a group is picked) or "all"; tapping asks for the opposite
import QtQuick
import HXTop

Rectangle {
    id: c
    property string check: "none"
    property color tint: Theme.pink
    signal toggled(bool on)
    implicitWidth: 18
    implicitHeight: 18
    radius: 5
    color: check === "none" ? "transparent" : tint
    border.color: check === "none" ? (hover.hovered ? Theme.pinkInk : Theme.textFaint) : tint
    Behavior on color { ColorAnimation { duration: Theme.durFast } }
    Text { anchors.centerIn: parent; visible: c.check === "all"; text: "✓"; color: Theme.textOnPink; font.pixelSize: 12; font.bold: true }
    Rectangle { anchors.centerIn: parent; visible: c.check === "some"; width: 9; height: 2; radius: 1; color: Theme.textOnPink }
    HoverHandler { id: hover; cursorShape: Qt.PointingHandCursor }
    // exclusive, so a row that also reacts to taps does not see this one
    TapHandler { gesturePolicy: TapHandler.ReleaseWithinBounds; onTapped: c.toggled(c.check !== "all") }
}
