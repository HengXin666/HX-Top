// A pill of options, one selected; options: [{key, label, count}]
import QtQuick
import HXTop

Rectangle {
    id: s
    property var options: []
    property string current
    signal picked(string key)
    implicitWidth: row.implicitWidth + 8
    implicitHeight: 34
    radius: 10
    color: Theme.surface
    border.color: Theme.line
    Row {
        id: row
        anchors.centerIn: parent
        spacing: 2
        Repeater {
            model: s.options
            delegate: Rectangle {
                required property var modelData
                width: lbl.implicitWidth + 24
                height: 26
                radius: 7
                color: s.current === modelData.key ? Theme.surfaceHi : "transparent"
                border.color: s.current === modelData.key ? Theme.line : "transparent"
                Text {
                    id: lbl
                    anchors.centerIn: parent
                    text: modelData.label + (modelData.count !== undefined ? "  " + modelData.count : "")
                    color: s.current === modelData.key ? Theme.text : Theme.textDim
                    font.pixelSize: 12
                    font.bold: s.current === modelData.key
                }
                TapHandler { onTapped: s.picked(modelData.key) }
                HoverHandler { cursorShape: Qt.PointingHandCursor }
            }
        }
    }
}
