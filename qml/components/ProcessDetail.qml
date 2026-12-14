// The selected process on the right of the Processes page: who started it, what it holds, whether to close it
import QtQuick
import QtQuick.Layouts
import HXTop

Card {
    id: d
    property int pid: 0
    property var p: ({})
    function refresh() { p = pid > 0 ? Hx.process(pid) : ({}) }
    onPidChanged: refresh()
    Connections { target: Hx; function onAnalysisChanged() { d.refresh() } }
    ColumnLayout {
        anchors { fill: parent; margins: 18 }
        spacing: 9
        visible: d.p.pid !== undefined
        Text { text: "プロセス · 进程详情"; color: Theme.textFaint; font.pixelSize: 11 }
        RowLayout {
            spacing: 12
            AppIcon { hints: d.p.hints || []; name: d.p.exe || ""; size: 36 }
            ColumnLayout {
                spacing: 1
                Layout.fillWidth: true
                Text { text: d.p.title || ""; color: Theme.text; font.pixelSize: 18; font.bold: true; elide: Text.ElideRight; Layout.fillWidth: true }
                Text { text: (d.p.exe || "") + " · pid " + d.pid; color: Theme.textFaint; font.pixelSize: 11; font.family: Theme.monoFamily }
            }
        }
        Rectangle { height: 1; color: Theme.line; Layout.fillWidth: true }
        Repeater {
            model: [["来源", d.p.source], ["工作区", d.p.workspace], ["内存", d.p.mem], ["CPU", d.p.cpu], ["运行", d.p.run], ["目录", d.p.cwd], ["端口", d.p.ports]]
            delegate: RowLayout {
                required property var modelData
                Layout.fillWidth: true
                spacing: 12
                Text { text: modelData[0]; color: Theme.textFaint; font.pixelSize: 12; Layout.preferredWidth: 40 }
                Text { text: modelData[1] || "—"; color: Theme.text; font.pixelSize: 12; elide: Text.ElideMiddle; Layout.fillWidth: true }
            }
        }
        Rectangle {
            Layout.fillWidth: true
            implicitHeight: adv.implicitHeight + 22
            radius: Theme.radius
            color: Theme.surfaceHi
            ColumnLayout {
                id: adv
                anchors { fill: parent; margins: 11 }
                spacing: 5
                RowLayout {
                    Text { text: "能不能关 ·"; color: Theme.textFaint; font.pixelSize: 12 }
                    Chip { visible: (d.p.safetyLabel || "") !== ""; text: d.p.safetyLabel || ""; tint: Theme.safetyColor(d.p.safety) }
                }
                Text { text: d.p.advice || ""; color: Theme.text; font.pixelSize: 12; wrapMode: Text.Wrap; Layout.fillWidth: true }
                Text { visible: (d.p.protected || "") !== ""; text: "不会被结束: " + (d.p.protected || ""); color: Theme.textFaint; font.pixelSize: 11; wrapMode: Text.Wrap; Layout.fillWidth: true }
            }
        }
        Rectangle {
            Layout.fillWidth: true
            implicitHeight: Math.min(cmd.implicitHeight + 16, 90)
            radius: 8
            color: "transparent"
            border.color: Theme.line
            clip: true
            Text { id: cmd; anchors { fill: parent; margins: 8 } text: d.p.cmdline || ""; color: Theme.textDim; font.pixelSize: 11; font.family: Theme.monoFamily; wrapMode: Text.WrapAnywhere }
        }
        Flow {
            Layout.fillWidth: true
            spacing: 8
            HxButton { text: "复制命令行"; onClicked: { Hx.copyText(d.p.cmdline); Dialogs.toast("命令行已复制") } }
            HxButton { visible: (d.p.workspacePath || "") !== ""; text: "打开工作区"; onClicked: Hx.openFolder(d.p.workspacePath) }
            HxButton { visible: (d.p.protected || "") === ""; kind: "danger"; text: "结束进程"; onClicked: Dialogs.confirmEnd([d.pid], "") }
        }
        Item { Layout.fillHeight: true }
    }
    Text { anchors.centerIn: parent; visible: d.p.pid === undefined; text: "点一个进程看详情"; color: Theme.textFaint; font.pixelSize: 13 }
}
