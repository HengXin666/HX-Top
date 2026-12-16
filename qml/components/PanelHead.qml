// A dashboard card's head: title, a status dot, a quiet note and a link to the page that explains it
import QtQuick
import QtQuick.Layouts
import HXTop

RowLayout {
    id: h
    property string title
    property string level: ""
    property string note
    property string target
    spacing: 8
    Text { text: h.title; color: Theme.text; font.pixelSize: 15; font.bold: true }
    LevelDot { visible: h.level !== ""; level: h.level || "normal"; Layout.alignment: Qt.AlignVCenter }
    Text { text: h.note; color: Theme.textFaint; font.pixelSize: 11; elide: Text.ElideRight; Layout.fillWidth: true }
    Text {
        visible: h.target !== ""
        text: "详情 ›"
        color: link.hovered ? Theme.pinkInk : Theme.textFaint
        font.pixelSize: 12
        font.bold: true
        HoverHandler { id: link; cursorShape: Qt.PointingHandCursor }
        TapHandler { onTapped: Dialogs.go(h.target) }
    }
}
