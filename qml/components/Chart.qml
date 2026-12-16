// Line chart over the last `points` (85) samples of Hx history, drawn with Canvas only on tick and only while visible.
// lines: [{key, series or color, main, fill}]; marks: [{v, color}] dashed level lines (e.g. the high threshold)
import QtQuick
import HXTop

Item {
    id: chart
    property var lines: []
    // fixed top of the scale, or 0 to follow the largest value
    property real max: 100
    property bool showGrid: true
    property var marks: []
    property real lineWidth: 2
    property int points: 85

    Canvas {
        id: canvas
        anchors.fill: parent
        renderStrategy: Canvas.Cooperative
        onPaint: {
            const ctx = getContext("2d")
            ctx.reset()
            const w = width, h = height
            if (chart.showGrid) {
                ctx.strokeStyle = Theme.line
                ctx.lineWidth = 1
                ctx.setLineDash([3, 4])
                for (let i = 1; i < 4; ++i) {
                    const y = Math.round(h * i / 4) + 0.5
                    ctx.beginPath(); ctx.moveTo(0, y); ctx.lineTo(w, y); ctx.stroke()
                }
                ctx.setLineDash([])
            }
            const data = chart.lines.map(l => Hx.series(l.key).slice(-chart.points))
            let top = chart.max
            if (top <= 0) {
                top = 1
                for (const d of data) for (const v of d) top = Math.max(top, v)
                top *= 1.15
            }
            ctx.setLineDash([4, 4])
            ctx.lineWidth = 1
            for (const m of chart.marks) {
                const y = Math.round(h - Math.min(m.v / top, 1) * (h - 2) - 1) + 0.5
                ctx.strokeStyle = m.color
                ctx.globalAlpha = 0.7
                ctx.beginPath(); ctx.moveTo(0, y); ctx.lineTo(w, y); ctx.stroke()
            }
            ctx.globalAlpha = 1
            ctx.setLineDash([])
            const step = w / (chart.points - 1)
            for (let k = 0; k < chart.lines.length; ++k) {
                const l = chart.lines[k], d = data[k]
                if (!d.length)
                    continue
                const color = l.color || Theme.series[l.series] || Theme.pink
                const x0 = w - (d.length - 1) * step
                ctx.beginPath()
                for (let i = 0; i < d.length; ++i) {
                    const x = x0 + i * step, y = h - Math.min(d[i] / top, 1) * (h - 2) - 1
                    i ? ctx.lineTo(x, y) : ctx.moveTo(x, y)
                }
                ctx.lineWidth = l.main ? chart.lineWidth : chart.lineWidth * 0.75
                ctx.strokeStyle = color
                ctx.globalAlpha = l.main ? 1 : 0.75
                ctx.stroke()
                if (l.fill ?? l.main) {
                    ctx.lineTo(w, h); ctx.lineTo(x0, h); ctx.closePath()
                    ctx.fillStyle = color
                    ctx.globalAlpha = Theme.dark ? 0.16 : 0.12
                    ctx.fill()
                }
                ctx.globalAlpha = 1
            }
        }
    }
    Connections {
        target: Hx
        function onTick() { if (chart.visible) canvas.requestPaint() }
    }
    Connections {
        target: Theme
        function onDarkChanged() { canvas.requestPaint() }
    }
    onLinesChanged: canvas.requestPaint()
    onVisibleChanged: if (visible) canvas.requestPaint()
}
