// One bar split into parts that add up to `total`: segments [{value, color, name, text}], drawn left to right. The
// parts are kept by position, so a live value only resizes them instead of rebuilding them every tick. Hovering
// shows each named part's `text` and `totalText` in HX-UI-Qt's Tooltip
import QtQuick
import HXTop
import HxUi as Ui

Rectangle {
    id: bar
    property var segments: []
    property real total: 1
    property string totalText
    // HX_TOP_HOVER_DEMO=bar:<demoKey> shows this bar's tooltip for screenshots
    property string demoKey
    readonly property string tip: segments.filter(s => s.name).map(s => s.name + "  " + (s.text || "")).concat(totalText ? [totalText] : []).join("\n")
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
    HoverHandler { id: hover }
    Ui.Tooltip { shown: hover.hovered || (bar.demoKey !== "" && AppInfo.demo("hover") === "bar:" + bar.demoKey); delay: 200; text: bar.tip }
}
