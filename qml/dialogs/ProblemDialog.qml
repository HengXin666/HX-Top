// One problem explained: what it is, the checks it failed with the measured values, the processes behind it and who
// started them, and what can be done (end, look at it in 进程, copy the command line, open its folder). Follows the
// live analysis while open; says so when the problem has gone away
import QtQuick
import QtQuick.Layouts
import HXTop

HxDialog {
    id: d
    property string key
    property var p: ({})
    readonly property bool gone: opened && p.key === undefined
    readonly property bool crash: p.kind === "crashes"
    readonly property bool canEnd: (p.endPids || []).length > 0 && p.safety !== "keep"
    function show(k) {
        key = k
        refresh()
        open()
    }
    function refresh() { p = Hx.problemDetail(key) }
    Connections { target: Hx; enabled: d.opened; function onAnalysisChanged() { d.refresh() } }

    width: Math.min(680, parent ? parent.width - 80 : 680)
    kicker: (p.title || "问题") + " · もんだい"
    title: gone ? "这个问题已经没了" : p.name || ""
    mood: gone ? "happy" : crash ? "alert" : "concerned"

    Text { visible: d.gone; text: "进程已经退出, 或者不再满足提出来的条件"; color: Theme.textDim; font.pixelSize: 13 }
    Text { visible: !d.gone; text: d.p.summary || ""; color: Theme.textDim; font.pixelSize: 13; wrapMode: Text.Wrap; Layout.fillWidth: true; Layout.rightMargin: 90 }

    // the measured values first
    GridLayout {
        visible: !d.gone
        Layout.fillWidth: true
        columns: 4
        columnSpacing: 12
        rowSpacing: 6
        Repeater {
            model: d.p.facts || []
            delegate: RowLayout {
                required property var modelData
                Layout.columnSpan: modelData.k === "来源" || modelData.k === "位置" || modelData.k === "程序" ? 2 : 1
                Layout.fillWidth: true
                spacing: 8
                Text { text: modelData.k; color: Theme.textFaint; font.pixelSize: 12 }
                Text { text: modelData.v; color: Theme.text; font.pixelSize: 13; font.bold: true; font.family: Theme.monoFamily; elide: Text.ElideMiddle; Layout.fillWidth: true }
            }
        }
    }

    Rectangle {
        visible: !d.gone
        Layout.fillWidth: true
        implicitHeight: whyCol.implicitHeight + 22
        radius: Theme.radius
        color: Theme.surfaceHi
        border.color: Theme.line
        ColumnLayout {
            id: whyCol
            anchors { left: parent.left; right: parent.right; top: parent.top; margins: 12 }
            spacing: 6
            Text { text: "为什么提出来"; color: Theme.textFaint; font.pixelSize: 11 }
            Repeater {
                model: d.p.why || []
                delegate: RowLayout {
                    required property string modelData
                    Layout.fillWidth: true
                    spacing: 8
                    Rectangle { width: 5; height: 5; radius: 3; color: Theme.pink; Layout.alignment: Qt.AlignTop; Layout.topMargin: 7 }
                    Text { text: modelData; color: Theme.text; font.pixelSize: 12; wrapMode: Text.Wrap; Layout.fillWidth: true }
                }
            }
        }
    }

    // the processes behind it: values, who started each, which ones the button ends
    ColumnLayout {
        visible: !d.gone && (d.p.procs || []).length > 0
        Layout.fillWidth: true
        spacing: 0
        Text { text: "进程 · 谁启动的"; color: Theme.textFaint; font.pixelSize: 11; Layout.bottomMargin: 4 }
        Repeater {
            model: (d.p.procs || []).slice(0, 4)
            delegate: ColumnLayout {
                required property var modelData
                Layout.fillWidth: true
                spacing: 2
                Rectangle { Layout.fillWidth: true; height: 1; color: Theme.line; Layout.bottomMargin: 4 }
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8
                    Text { text: modelData.name; color: Theme.text; font.pixelSize: 13; font.bold: true; elide: Text.ElideRight; Layout.maximumWidth: 180 }
                    Text { text: "pid " + modelData.pid; color: Theme.textFaint; font.pixelSize: 11; font.family: Theme.monoFamily }
                    Chip {
                        visible: d.canEnd || modelData.protected !== ""
                        text: modelData.protected !== "" ? "不会结束" : modelData.ending ? "会结束" : "保留"
                        tint: modelData.protected !== "" ? Theme.warn : modelData.ending ? Theme.pink : Theme.good
                    }
                    Item { Layout.fillWidth: true }
                    Text { text: modelData.memText + " · " + modelData.cpu + " · " + modelData.run; color: Theme.text; font.pixelSize: 12; font.family: Theme.monoFamily }
                }
                Text { text: "由 " + modelData.parent + " 启动"; color: Theme.textDim; font.pixelSize: 11; elide: Text.ElideRight; Layout.fillWidth: true }
                Text { text: modelData.protected !== "" ? modelData.protected : modelData.cwd; color: modelData.protected !== "" ? Theme.warn : Theme.textFaint; font.pixelSize: 11; font.family: Theme.monoFamily; elide: Text.ElideMiddle; Layout.fillWidth: true; Layout.bottomMargin: 4 }
            }
        }
        Text { visible: (d.p.procs || []).length > 4 || (d.p.more || 0) > 0; text: "还有 " + ((d.p.procs || []).length - 4 + (d.p.more || 0)) + " 个, 在 进程 里能看到全部"; color: Theme.textFaint; font.pixelSize: 11 }
    }

    RowLayout {
        visible: !d.gone
        Layout.fillWidth: true
        spacing: 8
        Text { text: "建议"; color: Theme.textFaint; font.pixelSize: 12 }
        Chip { text: d.p.safetyLabel || ""; tint: Theme.safetyColor(d.p.safety) }
        Text { text: d.p.recommendation || ""; color: Theme.text; font.pixelSize: 12; wrapMode: Text.Wrap; Layout.fillWidth: true }
    }

    RowLayout {
        Layout.fillWidth: true
        Layout.topMargin: 6
        spacing: 8
        HxButton {
            visible: !d.gone && !d.crash
            text: "在进程里看"
            onClicked: { const n = (d.p.procs || []).length ? d.p.procs[0].name : d.p.firstPid; d.close(); Dialogs.go("processes"); Hx.procQuery = String(n) }
        }
        HxButton { visible: !d.gone && (d.p.cmdline || "") !== ""; text: "复制命令行"; onClicked: { Hx.copyText(d.p.cmdline); Dialogs.toast("命令行已复制") } }
        HxButton { visible: !d.gone && d.crash && (d.p.crashCmd || "") !== ""; text: "复制 coredumpctl 命令"; onClicked: { Hx.copyText(d.p.crashCmd); Dialogs.toast("已复制: " + d.p.crashCmd) } }
        HxButton { visible: !d.gone && (d.p.folder || "") !== ""; text: "打开目录"; onClicked: Hx.openFolder(d.p.folder) }
        Item { Layout.fillWidth: true }
        HxButton { text: "关闭"; onClicked: d.close() }
        HxButton {
            visible: !d.gone && d.canEnd
            kind: d.p.safety === "safe" ? "primary" : "danger"
            text: "结束 " + (d.p.endPids || []).length + " 个 · 腾出 " + Theme.bytes(d.p.endBytes || 0)
            onClicked: { const pids = d.p.endPids; d.close(); Dialogs.confirmEnd(pids, "") }
        }
    }
}
