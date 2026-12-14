// One problem: its kind, what it is and who started it, the memory it holds, and the button that ends it.
// Compact rows (the overview) open the detail sheet when tapped; full rows (问题清单) pick themselves
import QtQuick
import QtQuick.Layouts
import HXTop

Item {
    id: r
    property var problem: ({})
    property bool compact: false
    property bool selected: false
    signal picked()
    implicitHeight: 64
    Rectangle { anchors.fill: parent; radius: 8; color: r.selected ? Qt.alpha(Theme.pink, 0.12) : hover.hovered ? Theme.surfaceHi : "transparent" }
    Rectangle { anchors { left: parent.left; right: parent.right; bottom: parent.bottom } height: 1; color: Theme.line }
    RowLayout {
        anchors { fill: parent; leftMargin: 6; rightMargin: 6 }
        spacing: 12
        Text {
            text: r.problem.kindLabel || ""
            color: r.problem.kind === "sustained_cpu" ? Theme.warn : r.problem.kind === "crashes" ? Theme.danger : Theme.textFaint
            font.pixelSize: 12
            Layout.preferredWidth: 58
        }
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 3
            RowLayout {
                spacing: 8
                Layout.fillWidth: true
                Text {
                    text: r.problem.name + ((r.problem.count || 1) > 1 ? " × " + r.problem.count : "")
                    color: Theme.text; font.pixelSize: 14; font.bold: true; elide: Text.ElideRight
                    Layout.maximumWidth: r.width * 0.45
                }
                Chip { text: r.problem.safetyLabel || ""; tint: Theme.safetyColor(r.problem.safety) }
            }
            Text { text: r.compact ? r.problem.sub : r.problem.summary; color: Theme.textFaint; font.pixelSize: 11; elide: Text.ElideRight; Layout.fillWidth: true }
        }
        Text {
            text: r.problem.kind === "crashes" ? r.problem.count + " 次" : Theme.bytes(r.problem.mem || 0)
            color: Theme.text; font.pixelSize: 13; font.bold: true; font.family: Theme.monoFamily
        }
        HxButton {
            Layout.preferredWidth: 64
            implicitHeight: 30
            visible: (r.problem.endPids || []).length > 0 && r.problem.safety !== "keep"
            text: "结束"
            onClicked: Dialogs.confirmEnd(r.problem.endPids, "")
        }
        HxButton {
            Layout.preferredWidth: 64
            implicitHeight: 30
            visible: !((r.problem.endPids || []).length > 0 && r.problem.safety !== "keep")
            text: "看看"
            onClicked: Dialogs.problem(r.problem.key)
        }
    }
    HoverHandler { id: hover; cursorShape: Qt.PointingHandCursor }
    TapHandler { onTapped: r.compact ? Dialogs.problem(r.problem.key) : r.picked() }
}
