// Filelight-style sunburst over DiskMapModel.segments. Canvas, repainted only when segments or hover change.
import QtQuick

Item {
    id: root
    property var segments: []
    property int rings: 5
    property var colors: ["#ff88ff", "#bc8cff", "#58c4ff", "#5b8fd6", "#a07a5c", "#7fb3e8", "#c79a74", "#d58ad5"]
    property color sheet: "#ffffff"
    property color ink: "#2b2b38"
    property color muted: "#8a8a99"
    property color otherColor: "#c9c4cf"
    property string centerTitle: ""
    property string centerValue: ""
    property string centerSub: ""
    property var hovered: null
    signal activated(var seg)
    signal centerClicked()

    readonly property real outer: Math.min(width, height) / 2 - 4
    readonly property real inner: outer * 0.26
    readonly property real ringW: (outer - inner) / rings

    function colorFor(s) {
        if (s.other) return otherColor
        const base = colors[s.top % colors.length]
        // Deeper rings fade toward the sheet: flat tints, no gradient.
        return Qt.tint(base, Qt.rgba(sheet.r, sheet.g, sheet.b, Math.min(0.62, (s.depth - 1) * 0.15)))
    }
    function hit(x, y) {
        const dx = x - width / 2, dy = y - height / 2
        const r = Math.sqrt(dx * dx + dy * dy)
        if (r < inner) return "center"
        if (r > outer) return null
        const depth = Math.floor((r - inner) / ringW) + 1
        let a = Math.atan2(dx, -dy) * 180 / Math.PI
        if (a < 0) a += 360
        for (let i = 0; i < segments.length; ++i) {
            const s = segments[i]
            if (s.depth === depth && a >= s.start && a < s.start + s.span) return s
        }
        return null
    }

    onSegmentsChanged: { hovered = null; canvas.requestPaint() }
    onHoveredChanged: canvas.requestPaint()
    onWidthChanged: canvas.requestPaint()
    onHeightChanged: canvas.requestPaint()

    Canvas {
        id: canvas
        anchors.fill: parent
        renderStrategy: Canvas.Cooperative
        onPaint: {
            const ctx = getContext("2d")
            ctx.reset()
            const cx = width / 2, cy = height / 2
            const toRad = d => (d - 90) * Math.PI / 180
            for (let i = 0; i < root.segments.length; ++i) {
                const s = root.segments[i]
                if (s.depth > root.rings) continue
                const r0 = root.inner + (s.depth - 1) * root.ringW, r1 = r0 + root.ringW
                ctx.beginPath()
                ctx.arc(cx, cy, r1, toRad(s.start), toRad(s.start + s.span), false)
                ctx.arc(cx, cy, r0, toRad(s.start + s.span), toRad(s.start), true)
                ctx.closePath()
                ctx.fillStyle = (root.hovered && root.hovered.id === s.id && s.id !== "") ? Qt.darker(root.colorFor(s), 1.18) : root.colorFor(s)
                ctx.fill()
                ctx.lineWidth = 1
                ctx.strokeStyle = root.sheet
                ctx.stroke()
            }
            ctx.beginPath()
            ctx.arc(cx, cy, root.inner - 2, 0, Math.PI * 2)
            ctx.fillStyle = root.sheet
            ctx.fill()
        }
    }

    Column {
        anchors.centerIn: parent
        width: root.inner * 1.6
        spacing: 2
        Text { width: parent.width; horizontalAlignment: Text.AlignHCenter; elide: Text.ElideMiddle; text: root.centerTitle; color: root.muted; font.pixelSize: 12 }
        Text { width: parent.width; horizontalAlignment: Text.AlignHCenter; text: root.centerValue; color: root.ink; font.pixelSize: 20; font.weight: Font.DemiBold }
        Text { width: parent.width; horizontalAlignment: Text.AlignHCenter; text: root.centerSub; color: root.muted; font.pixelSize: 11 }
    }

    MouseArea {
        anchors.fill: parent
        hoverEnabled: true
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        cursorShape: root.hovered && root.hovered.dir ? Qt.PointingHandCursor : Qt.ArrowCursor
        onPositionChanged: m => { const h = root.hit(m.x, m.y); root.hovered = (h === "center" || !h) ? null : h }
        onExited: root.hovered = null
        onClicked: m => {
            const h = root.hit(m.x, m.y)
            if (h === "center" || m.button === Qt.RightButton) root.centerClicked()
            else if (h) root.activated(h)
        }
    }
}
