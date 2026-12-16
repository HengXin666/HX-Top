// One cell per CPU thread, filled like the blog's heat grid: pink in four steps by how busy the thread is,
// the high level colour when it is pegged. Hover shows the thread and its busy core fraction
import QtQuick
import HXTop

Item {
    id: strip
    property var values: []
    property var levels: []
    property int columns: Math.min(16, Math.max(1, values.length))
    property int gap: 3
    readonly property int rows: Math.ceil(values.length / columns)
    readonly property real cell: Math.min((width - gap * (columns - 1)) / columns, 26)
    property int hovered: -1
    implicitHeight: rows * 16 + (rows - 1) * gap

    function fill(v, lv) {
        if (lv >= 2) return Theme.levelHigh
        const a = v < 0.05 ? 0.10 : v < 0.25 ? 0.25 : v < 0.5 ? 0.5 : v < 0.75 ? 0.75 : 1
        return Theme.soft(Theme.series.cpu, a)
    }

    Grid {
        id: grid
        columns: strip.columns
        spacing: strip.gap
        Repeater {
            model: strip.values.length
            delegate: Rectangle {
                required property int index
                width: strip.cell
                height: (strip.height - strip.gap * (strip.rows - 1)) / strip.rows
                radius: 3
                color: strip.fill(strip.values[index] || 0, strip.levels[index] || 0)
                border.width: strip.hovered === index ? 1.5 : 0
                border.color: Theme.text
                HoverHandler { onHoveredChanged: strip.hovered = hovered ? index : (strip.hovered === index ? -1 : strip.hovered) }
            }
        }
    }
    Text {
        visible: strip.hovered >= 0
        anchors { right: parent.right; bottom: parent.top; bottomMargin: 4 }
        text: "线程 " + strip.hovered + " · " + (strip.values[strip.hovered] || 0).toFixed(2) + " 核"
        color: Theme.textDim
        font.pixelSize: 11
        font.family: Theme.monoFamily
    }
}
