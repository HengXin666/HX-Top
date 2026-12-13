// "现在" / "需要处理 12" with an optional note on the right
import QtQuick
import QtQuick.Layouts
import HXTop

RowLayout {
    property string title
    property string count
    property string note
    spacing: 8
    Text { text: title; color: Theme.text; font.pixelSize: 17; font.bold: true }
    Text { text: count; visible: count !== ""; color: Theme.textFaint; font.pixelSize: 12; font.family: Theme.monoFamily }
    Item { Layout.fillWidth: true }
    Text { text: note; color: Theme.textFaint; font.pixelSize: 12; elide: Text.ElideRight; Layout.maximumWidth: 420 }
}
