// "OVERVIEW · そうらん" over the big page title, with an optional subtitle on the right of it
import QtQuick
import QtQuick.Layouts
import HXTop

ColumnLayout {
    property var entry
    property string subtitle
    spacing: 6
    // the search pill and window buttons sit on the right of the same strip
    Layout.maximumWidth: parent ? Math.max(200, parent.width - 470) : 600
    Layout.fillWidth: true
    Text {
        text: (entry ? entry.en : "") + "  ·  " + (entry ? entry.kana : "")
        color: Theme.textFaint
        font.pixelSize: 11
        font.letterSpacing: 2
    }
    RowLayout {
        spacing: 14
        Text { text: entry ? entry.title : ""; color: Theme.text; font.pixelSize: 28; font.bold: true }
        Text {
            Layout.fillWidth: true
            text: subtitle
            color: Theme.textDim
            font.pixelSize: 13
            elide: Text.ElideRight
        }
    }
}
