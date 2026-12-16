// One bar split into parts that add up to `total`: segments [{value, color}], drawn left to right. The parts
// are kept by position, so a live value only resizes them instead of rebuilding them every tick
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
            model: bar.segments.length
            delegate: Rectangle {
                required property int index
                readonly property var part: bar.segments[index] || ({ value: 0, color: "transparent" })
                width: bar.total > 0 ? bar.width * Math.max(0, part.value) / bar.total : 0
                height: bar.height
                color: part.color
            }
        }
    }
}
