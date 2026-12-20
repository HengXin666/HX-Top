// Line chart over the last `points` (85) samples of Hx history, painted in C++ (SeriesPlot) on tick and only while
// visible. lines: [{key, name, series or color, main, fill}]; marks: [{v, color}] dashed level lines (e.g. the high
// threshold). With `axes` (default) it labels the y axis in the main line's unit and the x axis as time ago; hovering
// shows a crosshair and HX-UI-Qt's ChartTooltip (time, each line's value) in the window overlay, so a clipping card
// never cuts it. `axes: false` keeps a bare sparkline that still answers hover
import QtQuick
import QtQuick.Controls.Basic as B
import HXTop
import HxUi as Ui

Item {
    id: chart
    property var lines: []
    property var marks: []
    property real max: 100
    property int points: 85
    property bool showGrid: true
    property real lineWidth: 2
    property bool axes: true
    property bool hoverEnabled: true

    readonly property int labelSize: 10
    readonly property real gutter: axes ? Math.ceil(yMetrics.width) + 6 : 0
    readonly property real xBand: axes ? labelSize + 6 : 0
    // HX_TOP_HOVER_DEMO=<main key>@<0..1> (spark:<key>@.. for a sparkline) pins the readout for screenshots
    readonly property real demoAt: {
        const m = AppInfo.demo("hover").split("@"), main = lines.find(l => l.main) || lines[0]
        return m.length === 2 && main && m[0] === (axes ? "" : "spark:") + main.key ? parseFloat(m[1]) : -1
    }
    readonly property bool live: hoverEnabled && hover.hovered
    readonly property var sample: live ? plot.sampleAt(hover.point.position.x - plot.x, plot.revision)
                                       : demoAt >= 0 ? plot.sampleAt(plot.width * demoAt, plot.revision) : null
    readonly property bool hovering: sample !== null && sample.rows !== undefined

    TextMetrics {
        id: yMetrics
        font.pixelSize: chart.labelSize
        font.family: Theme.monoFamily
        text: plot.yTicks.reduce((m, t) => t.label.length > m.length ? t.label : m, "")
    }

    SeriesPlot {
        id: plot
        x: chart.gutter
        y: chart.axes ? chart.labelSize / 2 : 0
        width: chart.width - x
        height: chart.height - y - chart.xBand
        source: Hx
        axes: chart.axes
        max: chart.max
        points: chart.points
        showGrid: chart.showGrid
        lineWidth: chart.lineWidth
        marks: chart.marks
        gridColor: Theme.line
        fillAlpha: Theme.dark ? 0.16 : 0.12
        plotLines: chart.lines.map(l => ({ key: l.key, name: l.name || "", color: l.color || Theme.series[l.series] || Theme.pink, main: !!l.main, fill: l.fill ?? !!l.main }))
    }
    Rectangle {
        visible: chart.axes
        x: plot.x
        y: plot.y + plot.height
        width: plot.width
        height: 1
        color: Theme.line
    }
    Repeater {
        model: chart.axes ? plot.yTicks : []
        delegate: Text {
            required property var modelData
            x: 0
            width: chart.gutter - 6
            y: plot.y + modelData.y - height / 2
            horizontalAlignment: Text.AlignRight
            text: modelData.label
            color: Theme.textFaint
            font.pixelSize: chart.labelSize
            font.family: Theme.monoFamily
        }
    }
    Repeater {
        model: chart.axes ? plot.xTicks : []
        delegate: Text {
            required property var modelData
            x: plot.x + Math.max(0, Math.min(plot.width - width, modelData.x - width / 2))
            y: plot.y + plot.height + 4
            text: modelData.label
            color: Theme.textFaint
            font.pixelSize: chart.labelSize
        }
    }

    Rectangle {
        visible: chart.hovering
        x: plot.x + (chart.sample ? chart.sample.x : 0)
        y: plot.y
        width: 1
        height: plot.height
        color: Theme.textFaint
    }
    Repeater {
        model: chart.hovering ? chart.sample.rows : []
        delegate: Rectangle {
            required property var modelData
            x: plot.x + chart.sample.x - width / 2
            y: plot.y + modelData.y - height / 2
            width: 7
            height: 7
            radius: 3.5
            color: modelData.color
            border.width: 1.5
            border.color: Theme.surface
        }
    }
    HoverHandler { id: hover; enabled: chart.hoverEnabled }

    B.Popup {
        id: tip
        visible: chart.hovering
        parent: chart
        padding: 0
        margins: 4
        closePolicy: B.Popup.NoAutoClose
        focus: false
        background: null
        readonly property real cx: plot.x + (chart.sample ? chart.sample.x : 0)
        x: cx + 12 + width <= chart.width ? cx + 12 : cx - 12 - width
        y: chart.axes ? Math.max(0, (chart.height - height) / 2) : -height - 6
        contentItem: Ui.ChartTooltip {
            elevation: 1
            title: chart.sample ? chart.sample.title : ""
            rows: chart.sample ? chart.sample.rows : []
        }
    }
}
