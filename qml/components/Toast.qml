// A short message at the bottom of the window that fades away by itself
import QtQuick
import HXTop

Rectangle {
    id: t
    function show(text) { label.text = text; opacity = 1; timer.restart() }
    width: Math.min(label.implicitWidth + 36, parent ? parent.width - 80 : 600)
    height: 40
    radius: 12
    color: Theme.surfaceHi
    border.color: Theme.line
    opacity: 0
    visible: opacity > 0
    Behavior on opacity { NumberAnimation { duration: Theme.durMed } }
    Text { id: label; anchors.centerIn: parent; width: parent.width - 28; color: Theme.text; font.pixelSize: 13; elide: Text.ElideRight; horizontalAlignment: Text.AlignHCenter }
    Timer { id: timer; interval: 3500; onTriggered: t.opacity = 0 }
}
