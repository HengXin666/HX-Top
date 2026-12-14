// One wire of the topology: a bezier from the source's output pin to the target's input pin. Dashed and faint
// when the link is down; while bytes flow, dots travel along it, faster and thicker with the rate, and the
// rate sits on the wire. Proxy over proxy and loops are drawn in the warning colour.
import QtQuick
import QtQuick.Shapes
import HXTop

Item {
    id: w
    required property string from
    required property string to
    required property string kind
    required property bool up
    required property real bps // -1 unknown
    required property int conns
    required property bool loop
    required property string linkState
    required property real x1
    required property real y1
    required property real x2
    required property real y2
    property bool live: false
    property real dim: 1

    readonly property bool flowing: up && bps >= 1
    readonly property color ink: loop ? Theme.warn
        : !up ? Theme.textFaint
        : kind === "proxy" ? Theme.violet
        : kind === "capture" || kind === "tun" ? Theme.sky
        : kind === "local" ? Theme.polka
        : kind === "direct" ? Theme.good
        : kind === "forward" ? Theme.brown
        : Theme.pinkInk
    // log scale: 1 KB/s thin and slow, 10 MB/s thick and fast
    readonly property real level: flowing ? Math.min(1, Math.log(Math.max(bps, 256) / 256) / Math.log(40960)) : 0
    readonly property real thickness: (up ? 1.6 : 1.2) + level * 3.4 + (loop ? 1.2 : 0)
    readonly property real dx: x2 > x1 + 24 ? Math.max(48, (x2 - x1) * 0.45) : 140
    readonly property real cx1: x1 + dx
    readonly property real cx2: x2 - dx
    property real phase: 0

    function bez(a, b, c, d, t) {
        const u = 1 - t
        return u * u * u * a + 3 * u * u * t * b + 3 * u * t * t * c + t * t * t * d
    }
    function rateText(v) {
        if (v >= 1048576) return (v / 1048576).toFixed(v >= 10485760 ? 0 : 1) + " MB/s"
        if (v >= 1024) return (v / 1024).toFixed(v >= 10240 ? 0 : 1) + " KB/s"
        return Math.round(v) + " B/s"
    }

    opacity: dim
    Behavior on opacity { NumberAnimation { duration: Theme.durMed } }

    Shape {
        anchors.fill: parent
        preferredRendererType: Shape.CurveRenderer
        ShapePath {
            fillColor: "transparent"
            strokeColor: Qt.alpha(w.ink, w.up ? 0.85 : 0.6)
            strokeWidth: w.thickness
            strokeStyle: w.up ? ShapePath.SolidLine : ShapePath.DashLine
            dashPattern: [3, 3]
            capStyle: ShapePath.RoundCap
            startX: w.x1
            startY: w.y1
            PathCubic {
                x: w.x2
                y: w.y2
                control1X: w.cx1
                control1Y: w.y1
                control2X: w.cx2
                control2Y: w.y2
            }
        }
    }

    // pins at both ends
    Repeater {
        model: [[w.x1, w.y1], [w.x2, w.y2]]
        delegate: Rectangle {
            required property var modelData
            x: modelData[0] - 4
            y: modelData[1] - 4
            width: 8
            height: 8
            radius: 4
            color: w.up ? w.ink : Theme.surface
            border.color: w.ink
            border.width: 1.5
        }
    }

    NumberAnimation on phase {
        from: 0
        to: 1
        loops: Animation.Infinite
        running: w.live && w.flowing
        duration: Math.round(3400 - 2700 * w.level)
    }
    Repeater {
        model: w.flowing ? 1 + Math.round(w.level * 2) : 0
        delegate: Rectangle {
            required property int index
            readonly property real t: (w.phase + index / (1 + Math.round(w.level * 2))) % 1
            width: w.thickness + 4
            height: width
            radius: width / 2
            x: w.bez(w.x1, w.cx1, w.cx2, w.x2, t) - width / 2
            y: w.bez(w.y1, w.y1, w.y2, w.y2, t) - height / 2
            color: w.ink
            border.color: Theme.surface
            border.width: 1
        }
    }

    // rate (or why it is down) at the middle of the wire
    Rectangle {
        readonly property string txt: w.flowing ? w.rateText(w.bps)
            : !w.up ? w.linkState
            : w.loop ? "代理套代理" : ""
        visible: txt !== ""
        x: w.bez(w.x1, w.cx1, w.cx2, w.x2, 0.5) - width / 2
        y: w.bez(w.y1, w.y1, w.y2, w.y2, 0.5) - height / 2
        width: rateLabel.implicitWidth + 10
        height: 18
        radius: 9
        color: Theme.sheet
        border.color: Qt.alpha(w.ink, 0.7)
        Text {
            id: rateLabel
            anchors.centerIn: parent
            text: parent.txt
            color: w.loop ? Theme.warn : w.up ? Theme.text : Theme.textDim
            font.pixelSize: 10
            font.bold: w.flowing
            font.family: Theme.monoFamily
        }
    }
}
