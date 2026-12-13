// A small rounded label; tinted when a colour is given
import QtQuick
import HXTop

Rectangle {
    id: c
    property string text
    property color tint: Theme.textFaint
    property bool mono: false
    implicitWidth: label.implicitWidth + 14
    implicitHeight: 20
    radius: 6
    color: Qt.alpha(tint, Theme.dark ? 0.16 : 0.12)
    border.color: Qt.alpha(tint, 0.55)
    Text {
        id: label
        anchors.centerIn: parent
        text: c.text
        color: c.tint
        font.pixelSize: 11
        font.bold: true
        font.family: c.mono ? Theme.monoFamily : Theme.fontFamily
    }
}
