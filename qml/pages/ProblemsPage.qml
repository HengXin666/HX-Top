// 问题清单: every problem, filtered by kind, with the selected one explained on the right
import QtQuick
import QtQuick.Layouts
import HXTop

Item {
    id: page
    property var entry
    property bool shown
    property string kind: "all"
    property string selectedKey
    readonly property var sum: Hx.summary
    readonly property var selected: {
        for (let i = 0; i < Hx.problemRows.count; ++i) {
            const r = Hx.problemRows.get(i)
            if (r.key === selectedKey) return r
        }
        return Hx.problemRows.count ? Hx.problemRows.get(0) : null
    }
    readonly property var kinds: [
        { key: "all", label: "全部" },
        { key: "idle_heavy", label: "闲置占用" },
        { key: "duplicate", label: "重复运行" },
        { key: "sustained_cpu", label: "一直很忙" },
        { key: "crashes", label: "反复崩溃" }
    ]

    ColumnLayout {
        anchors.fill: parent
        spacing: 16
        PageHeader { entry: page.entry; subtitle: "哪些进程该处理, 是谁启动的, 关了会怎样" }
        RowLayout {
            Layout.fillWidth: true
            Segmented { options: page.kinds; current: page.kind; onPicked: k => page.kind = k }
            Item { Layout.fillWidth: true }
            HxButton {
                kind: "primary"
                visible: (page.sum.endableCount || 0) > 0
                text: "结束可以关的 " + page.sum.endableCount + " 项"
                onClicked: Dialogs.confirmEnd(page.sum.endablePids, "")
            }
        }
        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 14
            Card {
                Layout.fillWidth: true
                Layout.fillHeight: true
                ListView {
                    id: list
                    anchors { fill: parent; margins: 10 }
                    clip: true
                    model: Hx.problemRows
                    boundsBehavior: Flickable.StopAtBounds
                    delegate: ProblemRow {
                        required property var row
                        width: list.width
                        height: page.kind === "all" || row.kind === page.kind ? 64 : 0
                        visible: height > 0
                        problem: row
                        selected: page.selected && page.selected.key === row.key
                        onPicked: page.selectedKey = row.key
                    }
                }
                ColumnLayout {
                    anchors.centerIn: parent
                    visible: Hx.hasAnalysis && Hx.problemRows.count === 0
                    spacing: 8
                    Mascot { mood: "happy"; Layout.preferredHeight: 120; Layout.preferredWidth: 110; Layout.alignment: Qt.AlignHCenter }
                    Text { text: "都挺好, 没有要处理的"; color: Theme.text; font.pixelSize: 16; font.bold: true; Layout.alignment: Qt.AlignHCenter }
                    Text { text: (page.sum.procCount || 0) + " 个进程里没有闲着占内存, 重复运行或一直很忙的\n最近 24 小时也没有程序反复崩溃"; color: Theme.textFaint; font.pixelSize: 12; horizontalAlignment: Text.AlignHCenter }
                }
            }
            Card {
                Layout.preferredWidth: 320
                Layout.fillHeight: true
                visible: page.selected !== null
                ColumnLayout {
                    anchors { fill: parent; margins: 18 }
                    spacing: 10
                    Text { text: "選択中 · 选中的问题"; color: Theme.textFaint; font.pixelSize: 11 }
                    Text { text: page.selected ? page.selected.title : ""; color: Theme.pinkInk; font.pixelSize: 12; font.bold: true }
                    Text { text: page.selected ? page.selected.name : ""; color: Theme.text; font.pixelSize: 18; font.bold: true; wrapMode: Text.Wrap; Layout.fillWidth: true }
                    Text { text: page.selected ? page.selected.summary : ""; color: Theme.textDim; font.pixelSize: 13; wrapMode: Text.Wrap; Layout.fillWidth: true }
                    Rectangle { height: 1; color: Theme.line; Layout.fillWidth: true }
                    KV { k: "来源"; v: page.selected ? page.selected.source : "" }
                    KV { k: "位置"; v: page.selected ? page.selected.workspace : "" }
                    KV { k: page.selected && page.selected.kind === "crashes" ? "次数" : "内存"; v: page.selected ? (page.selected.kind === "crashes" ? page.selected.count + " 次" : Theme.bytes(page.selected.mem)) : "" }
                    Rectangle {
                        Layout.fillWidth: true
                        implicitHeight: adv.implicitHeight + 24
                        radius: Theme.radius
                        color: Theme.surfaceHi
                        ColumnLayout {
                            id: adv
                            anchors { fill: parent; margins: 12 }
                            spacing: 6
                            RowLayout { Text { text: "建议"; color: Theme.textFaint; font.pixelSize: 12 } Chip { text: page.selected ? page.selected.safetyLabel : ""; tint: Theme.safetyColor(page.selected ? page.selected.safety : "") } }
                            Text { text: page.selected ? page.selected.recommendation : ""; color: Theme.text; font.pixelSize: 13; wrapMode: Text.Wrap; Layout.fillWidth: true }
                        }
                    }
                    Item { Layout.fillHeight: true }
                    HxButton {
                        Layout.fillWidth: true
                        text: "看详情: 为什么, 谁启动的"
                        onClicked: Dialogs.problem(page.selected.key)
                    }
                    HxButton {
                        Layout.fillWidth: true
                        kind: page.selected && page.selected.safety === "safe" ? "primary" : "secondary"
                        visible: page.selected && page.selected.endPids.length > 0 && page.selected.safety !== "keep"
                        text: "结束 " + (page.selected ? page.selected.endPids.length : 0) + " 个进程"
                        onClicked: Dialogs.confirmEnd(page.selected.endPids, "")
                    }
                }
            }
        }
    }

    component KV: RowLayout {
        property string k
        property string v
        Layout.fillWidth: true
        spacing: 12
        Text { text: parent.k; color: Theme.textFaint; font.pixelSize: 12; Layout.preferredWidth: 40 }
        Text { text: parent.v; color: Theme.text; font.pixelSize: 12; elide: Text.ElideMiddle; Layout.fillWidth: true }
    }
}
