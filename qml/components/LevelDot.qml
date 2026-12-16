// A status dot in the level's colour (Theme.levelColor); normal is a quiet green
import QtQuick
import HXTop

Rectangle {
    property string level: "normal"
    implicitWidth: 8
    implicitHeight: 8
    radius: width / 2
    color: Theme.levelColor(level)
    Behavior on color { ColorAnimation { duration: Theme.durFast } }
}
