// One node of the topology: what it is, its name, address or pid, and its live numbers. Drag to move it,
// click to pick out its wires, hover for details (the view shows them).
import QtQuick
import HXTop

Rectangle {
    id: n
    required property string nid
    required property string kind
    required property string label
    required property string sub
    required property bool up
    required property bool warn
    required property real rx
    required property real tx
    required property real rate
    required property int conns
    required property string ports
    required property real nx
    required property real ny
    required property real nw
    required property real nh
    property real dim: 1
    property bool picked: false
    signal moved(string id, real x, real y)
    signal tapped(string id)
    signal hovered(string id, bool on)

    readonly property color ink: warn ? Theme.warn
        : kind === "process" || kind === "others" ? Theme.pinkInk
        : kind === "proxy" ? Theme.violet
        : kind === "tun" ? Theme.sky
        : kind === "gateway" || kind === "internet" ? Theme.polka
        : kind === "bridge" || kind === "virtual" ? Theme.brown
        : kind === "loopback" ? Theme.textDim
        : kind === "vpn" ? Theme.cream
        : Theme.pinkInk
    readonly property string kindText: ({
        process: "程序", others: "程序", proxy: "代理核心", tun: "TUN", nic: "网卡", bridge: "网桥",
        loopback: "回环", vpn: "VPN", virtual: "虚拟网卡", gateway: "网关", internet: "互联网"
    })[kind] || kind
    readonly property bool isIf: rx >= 0 || tx >= 0

    function rateText(v) {
        if (v === undefined || v === null || v < 0) return "–"
        if (v >= 1048576) return (v / 1048576).toFixed(1) + " MB/s"
        if (v >= 1024) return (v / 1024).toFixed(v >= 10240 ? 0 : 1) + " KB/s"
        return Math.round(v) + " B/s"
    }

    x: nx
    y: ny
    width: nw
    height: nh
    radius: 10
    color: Theme.surface
    border.width: picked || warn ? 2 : 1
    border.color: picked ? Theme.pink : warn ? Theme.warn : up ? Qt.alpha(ink, 0.6) : Theme.line
    opacity: dim * (up ? 1 : 0.8)
    Behavior on opacity { NumberAnimation { duration: Theme.durMed } }

    // kind strip
    Rectangle {
        x: 1
        y: 1
        width: parent.width - 2
        height: 22
        radius: 9
        color: Qt.alpha(n.ink, Theme.dark ? 0.16 : 0.10)
        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 9; color: parent.color }
        Text {
            x: 10
            anchors.verticalCenter: parent.verticalCenter
            text: n.kindText
            color: n.ink
            font.pixelSize: 10
            font.bold: true
        }
        Row {
            anchors.right: parent.right
            anchors.rightMargin: 10
            anchors.verticalCenter: parent.verticalCenter
            spacing: 5
            Text {
                text: n.warn ? "注意" : n.up ? (n.isIf ? "已连接" : "") : (n.isIf ? "断开" : "不可达")
                color: n.warn ? Theme.warn : n.up ? Theme.good : Theme.textFaint
                font.pixelSize: 10
                anchors.verticalCenter: parent.verticalCenter
            }
            Rectangle {
                width: 7
                height: 7
                radius: 3.5
                anchors.verticalCenter: parent.verticalCenter
                color: n.warn ? Theme.warn : n.up ? Theme.good : "transparent"
                border.color: n.warn ? Theme.warn : n.up ? Theme.good : Theme.textFaint
            }
        }
    }

    Column {
        x: 10
        y: 28
        width: parent.width - 20
        spacing: 2
        Text {
            width: parent.width
            text: n.label
            color: Theme.text
            font.pixelSize: 13
            font.bold: true
            elide: Text.ElideMiddle
        }
        Text {
            width: parent.width
            visible: text !== ""
            text: n.sub
            color: Theme.textDim
            font.pixelSize: 11
            font.family: Theme.monoFamily
            elide: Text.ElideRight
        }
        Text {
            width: parent.width
            visible: text !== ""
            text: n.isIf ? "↓ " + n.rateText(n.rx) + "   ↑ " + n.rateText(n.tx)
                : n.rate >= 0 ? n.rateText(n.rate) + (n.conns ? "  ·  " + n.conns + " 连接" : "")
                : n.conns ? n.conns + " 连接" : ""
            color: Theme.text
            font.pixelSize: 11
            font.family: Theme.monoFamily
            elide: Text.ElideRight
        }
        Text {
            width: parent.width
            visible: n.ports !== ""
            text: n.ports
            color: Theme.violet
            font.pixelSize: 10
            font.family: Theme.monoFamily
            elide: Text.ElideRight
        }
    }

    HoverHandler {
        cursorShape: drag.active ? Qt.ClosedHandCursor : Qt.OpenHandCursor
        onHoveredChanged: n.hovered(n.nid, hovered)
    }
    TapHandler { onTapped: n.tapped(n.nid) }
    DragHandler {
        id: drag
        target: null
        property point start
        property point origin
        onActiveChanged: if (active) { start = centroid.scenePosition; origin = Qt.point(n.x, n.y) }
        onCentroidChanged: {
            if (!active) return
            const s = n.parent ? n.parent.scale : 1
            n.moved(n.nid, origin.x + (centroid.scenePosition.x - start.x) / s,
                    origin.y + (centroid.scenePosition.y - start.y) / s)
        }
    }
}
