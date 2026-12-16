// 处理器 / 内存 / 显卡 / 磁盘 / 网络 / 电池: one layout fed by Hx.devicePage(id): the big number and its chart,
// six stat tiles, a list and the driver's facts
import QtQuick
import QtQuick.Layouts
import HXTop

Item {
    id: page
    property var entry
    property bool shown
    property int index: 0
    // false when another page embeds this one under its own header (网络 → 网卡)
    property bool showHeader: true
    property var spec: ({})
    function refresh() { if (entry) spec = Hx.devicePage(entry.id, index) }
    onEntryChanged: refresh()
    onIndexChanged: refresh()
    Binding { target: Hx; property: "wantProcesses"; value: page.shown && page.entry && page.entry.id === "cpu"; restoreMode: Binding.RestoreValue }
    Connections { target: Hx; function onTick() { if (page.shown) page.refresh() } }

    Flickable {
        anchors.fill: parent
        contentHeight: col.implicitHeight
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        ColumnLayout {
            id: col
            width: parent.width
            spacing: 16
            PageHeader { visible: page.showHeader; entry: page.entry; subtitle: page.spec.subtitle || "" }
            Segmented {
                visible: (page.spec.tabs || []).length > 1
                options: (page.spec.tabs || []).map((t, i) => ({ key: String(i), label: t }))
                current: String(page.index)
                onPicked: k => page.index = parseInt(k)
            }
            Card {
                Layout.fillWidth: true
                Layout.preferredHeight: 300
                visible: page.spec.empty === undefined
                ColumnLayout {
                    anchors { fill: parent; margins: 18 }
                    spacing: 6
                    RowLayout {
                        spacing: 12
                        Text { text: page.spec.value || ""; color: Theme.text; font.pixelSize: 28; font.bold: true; font.family: Theme.monoFamily }
                        Text { text: page.spec.valueSub || ""; textFormat: Text.StyledText; color: Theme.textDim; font.pixelSize: 12; elide: Text.ElideRight; Layout.fillWidth: true }
                        Repeater {
                            model: page.spec.legend || []
                            delegate: Row {
                                required property var modelData
                                spacing: 5
                                Rectangle { width: 8; height: 8; radius: 2; color: Theme.series[modelData.series]; anchors.verticalCenter: parent.verticalCenter }
                                Text { text: modelData.label; color: Theme.textDim; font.pixelSize: 11 }
                            }
                        }
                    }
                    Chart { Layout.fillWidth: true; Layout.fillHeight: true; lines: page.spec.lines || []; max: page.spec.max || 0 }
                    RowLayout {
                        Text { text: "84 秒前"; color: Theme.textFaint; font.pixelSize: 10 }
                        Item { Layout.fillWidth: true }
                        Text { text: page.spec.axis || ""; color: Theme.textFaint; font.pixelSize: 10 }
                        Item { Layout.fillWidth: true }
                        Text { text: "现在"; color: Theme.textFaint; font.pixelSize: 10 }
                    }
                }
            }
            Card {
                Layout.fillWidth: true
                Layout.preferredHeight: 200
                visible: page.spec.empty !== undefined
                Text { anchors.centerIn: parent; text: page.spec.empty || ""; color: Theme.textFaint; font.pixelSize: 14 }
            }
            Card {
                Layout.fillWidth: true
                Layout.preferredHeight: grid.implicitHeight
                visible: (page.spec.stats || []).length > 0
                GridLayout {
                    id: grid
                    anchors.fill: parent
                    columns: 3
                    rowSpacing: 0
                    columnSpacing: 0
                    Repeater {
                        model: page.spec.stats || []
                        delegate: StatTile {
                            required property var modelData
                            Layout.fillWidth: true
                            Layout.preferredWidth: 1
                            label: modelData.label; value: modelData.value; unit: modelData.unit; sub: modelData.sub; level: modelData.level
                        }
                    }
                }
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: 14
                visible: page.spec.empty === undefined
                Card {
                    Layout.fillWidth: true
                    Layout.preferredWidth: 3
                    Layout.preferredHeight: Math.max(listCol.implicitHeight + 32, 120)
                    Layout.alignment: Qt.AlignTop
                    ColumnLayout {
                        id: listCol
                        anchors { left: parent.left; right: parent.right; top: parent.top; margins: 16 }
                        spacing: 2
                        SectionHead { title: page.spec.listTitle || ""; note: page.spec.listDesc || ""; Layout.fillWidth: true }
                        Repeater {
                            model: page.spec.list || []
                            delegate: BarRow {
                                required property var modelData
                                Layout.fillWidth: true
                                name: modelData.name; sub: modelData.sub; value: modelData.value; frac: modelData.frac
                                tint: Theme.series[{ cpu: "cpu", memory: "mem", gpu: "gpu", disk: "disk", network: "net", battery: "bat" }[page.entry ? page.entry.id : "cpu"]]
                            }
                        }
                    }
                }
                Card {
                    Layout.fillWidth: true
                    Layout.preferredWidth: 2
                    Layout.preferredHeight: Math.max(infoCol.implicitHeight + 32, 120)
                    Layout.alignment: Qt.AlignTop
                    ColumnLayout {
                        id: infoCol
                        anchors { left: parent.left; right: parent.right; top: parent.top; margins: 16 }
                        spacing: 8
                        SectionHead { title: "信息"; note: "驱动和系统给出的"; Layout.fillWidth: true }
                        Repeater {
                            model: page.spec.info || []
                            delegate: RowLayout {
                                required property var modelData
                                Layout.fillWidth: true
                                Text { text: modelData.k; color: Theme.textFaint; font.pixelSize: 12; Layout.preferredWidth: 72 }
                                Text { text: modelData.v; color: Theme.text; font.pixelSize: 12; elide: Text.ElideRight; Layout.fillWidth: true }
                            }
                        }
                    }
                }
            }
            Item { height: 6 }
        }
    }
}
