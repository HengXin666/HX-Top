// 占用最多: sources by memory and by CPU side by side; a row opens 来源
import QtQuick
import QtQuick.Layouts
import HXTop

Card {
    id: card
    property var sum: ({})
    readonly property var byMem: (sum.topGroups || []).slice(0, 5)
    readonly property var byCpu: (sum.topCpu || []).slice(0, 5)
    readonly property real cpuMax: byCpu.length ? Math.max(byCpu[0].cores, 0.01) : 1

    ColumnLayout {
        anchors { fill: parent; margins: 16 }
        spacing: 6
        PanelHead { title: "占用最多"; note: "按来源合计, 每 15 秒"; target: "origins"; Layout.fillWidth: true }
        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 20
            List { title: "内存加交换"; rows: card.byMem.map(t => ({ label: t.label, hints: [t.label], value: Theme.bytes(t.bytes), frac: t.frac, tint: Theme.series.mem })) }
            List { title: "处理器"; rows: card.byCpu.map(t => ({ label: t.label, hints: [t.label], value: t.coresText, frac: t.cores / card.cpuMax, tint: Theme.series.cpu })); empty: "没有在忙的来源" }
        }
    }

    component List: ColumnLayout {
        id: list
        property string title
        property var rows: []
        property string empty: ""
        Layout.fillWidth: true
        Layout.preferredWidth: 1
        Layout.alignment: Qt.AlignTop
        spacing: 0
        Text { text: list.title; color: Theme.textFaint; font.pixelSize: 11 }
        Repeater {
            model: list.rows
            delegate: BarRow {
                required property var modelData
                Layout.fillWidth: true
                implicitHeight: 40
                showIcon: true
                hints: modelData.hints
                name: modelData.label
                value: modelData.value
                frac: modelData.frac
                tint: modelData.tint
                HoverHandler { cursorShape: Qt.PointingHandCursor }
                TapHandler { onTapped: Dialogs.go("origins") }
            }
        }
        Text { visible: list.rows.length === 0 && list.empty !== ""; text: list.empty; color: Theme.textFaint; font.pixelSize: 12; Layout.topMargin: 8 }
    }
}
