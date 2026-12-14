// 结束这 N 个进程?: who gets SIGTERM, who is left alone and why, how much memory comes back
import QtQuick
import QtQuick.Layouts
import HXTop

HxDialog {
    id: d
    property var plan: ({ targets: [], skipped: [], bytes: 0 })
    property string heading
    function ask(pids, title) {
        plan = Hx.endPlan(pids)
        heading = title
        open()
    }
    kicker: "CONFIRM · かくにん"
    mood: plan.targets.length ? "calm" : "alert"
    title: heading !== "" ? heading : plan.targets.length === 1 ? "结束 " + plan.targets[0].name + "?" : "结束这 " + plan.targets.length + " 个进程?"
    Text { textFormat: Text.StyledText; text: "合计腾出 <b>" + Theme.bytes(d.plan.bytes) + "</b>"; color: Theme.textDim; font.pixelSize: 13 }
    Repeater {
        model: d.plan.targets.slice(0, 6)
        delegate: RowLayout {
            required property var modelData
            Layout.fillWidth: true
            Text { text: modelData.name; color: Theme.text; font.pixelSize: 12; font.bold: true; elide: Text.ElideRight; Layout.fillWidth: true }
            Text { text: "pid " + modelData.pid; color: Theme.textFaint; font.pixelSize: 11; font.family: Theme.monoFamily }
            Text { text: Theme.bytes(modelData.mem); color: Theme.text; font.pixelSize: 12; font.family: Theme.monoFamily; Layout.preferredWidth: 70; horizontalAlignment: Text.AlignRight }
        }
    }
    Text { visible: d.plan.targets.length > 6; text: "还有 " + (d.plan.targets.length - 6) + " 个"; color: Theme.textFaint; font.pixelSize: 12 }
    Repeater {
        model: d.plan.skipped.slice(0, 4)
        delegate: Text {
            required property var modelData
            text: modelData.name + " (pid " + modelData.pid + ") 不会结束: " + modelData.why
            color: Theme.warn
            font.pixelSize: 12
            wrapMode: Text.Wrap
            Layout.fillWidth: true
        }
    }
    Text { text: "先发 SIGTERM 让它们自己退出, 宽限期后还在才 SIGKILL; 动手前按 pid 和启动时间再核对一次, 不会误杀新起的进程"; color: Theme.textFaint; font.pixelSize: 11; wrapMode: Text.Wrap; Layout.fillWidth: true }
    RowLayout {
        Layout.fillWidth: true
        Layout.topMargin: 6
        Item { Layout.fillWidth: true }
        HxButton { text: "取消"; onClicked: d.close() }
        HxButton {
            kind: "danger"
            enabled: d.plan.targets.length > 0
            text: "结束 " + d.plan.targets.length + " 个"
            onClicked: { Hx.endPids(d.plan.targets.map(t => t.pid)); d.close() }
        }
    }
}
