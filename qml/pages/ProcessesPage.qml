// 进程: groups by origin (numbers match the overview), by app, or flat; a click shows the process on the right
import QtQuick
import QtQuick.Layouts
import HXTop

Item {
    id: page
    property var entry
    property bool shown
    property int selectedPid: 0
    Binding { target: Hx; property: "wantProcesses"; value: page.shown; restoreMode: Binding.RestoreValue }

    ColumnLayout {
        anchors.fill: parent
        spacing: 14
        PageHeader { entry: page.entry; subtitle: "" }
        RowLayout {
            Layout.fillWidth: true
            spacing: 16
            Segmented {
                options: [{ key: "origin", label: "按来源", count: Hx.summary.sourceCount }, { key: "app", label: "按应用" }, { key: "flat", label: "平铺", count: Hx.summary.procCount }]
                current: Hx.procMode
                onPicked: k => Hx.procMode = k
            }
            Text { text: Hx.procMode === "origin" ? "按来源分组, 数字和总览一致" : Hx.procMode === "app" ? "同名的应用合在一起" : "所有进程, 按内存排序"; color: Theme.textDim; font.pixelSize: 12; Layout.fillWidth: true; elide: Text.ElideRight }
        }
        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 14
            Card {
                Layout.fillWidth: true
                Layout.fillHeight: true
                ColumnLayout {
                    anchors.fill: parent
                    spacing: 0
                    RowLayout {
                        Layout.fillWidth: true
                        Layout.preferredHeight: 34
                        Layout.leftMargin: 18
                        Layout.rightMargin: 22
                        spacing: 0
                        Text { text: "名称"; color: Theme.textFaint; font.pixelSize: 12; Layout.fillWidth: true }
                        Head { text: "内存" }
                        Head { text: "交换" }
                        Head { text: "CPU 核" }
                        Head { text: "运行"; w: 96 }
                    }
                    Rectangle { Layout.fillWidth: true; height: 1; color: Theme.line }
                    ListView {
                        id: list
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        clip: true
                        model: Hx.procRows
                        boundsBehavior: Flickable.StopAtBounds
                        reuseItems: true
                        delegate: ProcRow { required property var row; width: list.width; data_: row; selectedPid: page.selectedPid; onPickedPid: pid => page.selectedPid = pid }
                    }
                }
                Text { anchors.centerIn: parent; visible: !Hx.hasAnalysis; text: "正在读进程…"; color: Theme.textFaint }
            }
            // the detail column only takes room once a process is picked, so names are not cut short
            ProcessDetail { visible: page.selectedPid > 0; Layout.preferredWidth: 330; Layout.fillHeight: true; pid: page.selectedPid }
        }
    }

    component Head: Text {
        property int w: 78
        color: Theme.textFaint
        font.pixelSize: 12
        horizontalAlignment: Text.AlignRight
        Layout.preferredWidth: w
    }
}
