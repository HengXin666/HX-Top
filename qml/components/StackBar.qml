// One bar split into parts that add up to `total`: segments [{value, color}], drawn left to right
import QtQuick
import HXTop

Rectangle {
    id: bar
    property var segments: []
    property real total: 1
    implicitHeight: 10
    radius: 3
    color: Theme.surfaceHi
    clip: true
    Row {
        anchors.fill: parent
        Repeater {
            model: bar.segments
            delegate: Rectangle {
                required property var modelData
                width: bar.total > 0 ? bar.width * Math.max(0, modelData.value) / bar.total : 0
                height: bar.height
                color: modelData.color
                Behavior on width { NumberAnimation { duration: Theme.durMed; easing.type: Easing.OutCubic } }
            }
        }
    }
}
