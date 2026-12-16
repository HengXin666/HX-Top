// Line chart over the last `points` (85) samples of Hx history, painted in C++ (SeriesPlot) on tick and only while visible.
// lines: [{key, series or color, main, fill}]; marks: [{v, color}] dashed level lines (e.g. the high threshold)
import QtQuick
import HXTop

SeriesPlot {
    id: chart
    property var lines: []
    source: Hx
    gridColor: Theme.line
    fillAlpha: Theme.dark ? 0.16 : 0.12
    plotLines: lines.map(l => ({ key: l.key, color: l.color || Theme.series[l.series] || Theme.pink, main: !!l.main, fill: l.fill ?? !!l.main }))
}
