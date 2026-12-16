// A small label over a mono value; the value takes its level colour
import QtQuick
import QtQuick.Layouts
import HXTop

ColumnLayout {
    id: f
    property string label
    property string value
    property string level: "normal"
    spacing: 1
    Text { text: f.label; color: Theme.textFaint; font.pixelSize: 11 }
    Text { text: f.value; color: Theme.levelText(f.level); font.pixelSize: 14; font.bold: true; font.family: Theme.monoFamily; Behavior on color { ColorAnimation { duration: Theme.durFast } } }
}
