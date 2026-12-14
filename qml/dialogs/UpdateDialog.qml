// The update flow: checking, up to date, a new version (what will happen), downloading, done (restart), failed
import QtQuick
import QtQuick.Layouts
import HXTop

HxDialog {
    id: d
    readonly property string st: Updater.state
    kicker: "UPDATE · アップデート"
    mood: st === "failed" ? "alert" : st === "available" || st === "done" ? "happy" : st === "downloading" ? "busy" : "calm"
    title: st === "checking" ? "检查更新"
         : st === "latest" ? "已是最新版本"
         : st === "available" ? "HX-Top " + Updater.latest + " 可以更新了"
         : st === "downloading" ? "正在下载 " + Updater.latest
         : st === "done" ? "已更新到 " + Updater.latest
         : st === "failed" ? "更新失败" : "检查更新"
    closePolicy: st === "downloading" ? 0 : 3
    Text {
        Layout.fillWidth: true
        wrapMode: Text.Wrap
        color: d.st === "failed" ? Theme.danger : Theme.textDim
        font.pixelSize: 13
        text: d.st === "checking" ? "正在问 GitHub…"
            : d.st === "latest" ? "当前 " + Updater.current + " (最新发布 " + Updater.latest + ")"
            : d.st === "available" ? "现在是 " + Updater.current + " · 从 GitHub Releases 下载, 替换当前这个 AppImage"
            : d.st === "downloading" ? "下载完才替换; 中途失败, 现在的版本不受影响"
            : d.st === "done" ? "新文件已经校验并替换, 重启 HX-Top 后生效"
            : d.st === "failed" ? Updater.error : ""
    }
    ColumnLayout {
        visible: d.st === "available"
        Layout.fillWidth: true
        spacing: 6
        Text { text: "这次会做的事"; color: Theme.textFaint; font.pixelSize: 12 }
        Repeater {
            model: ["下载 " + Updater.asset + " (" + Theme.bytes(Updater.size) + ")", "按 SHA-1 校验, 确认是 AppImage 后才替换, 保留文件权限", "更新内容见发布页 " + Updater.page]
            delegate: Text { required property var modelData; text: "·  " + modelData; color: Theme.text; font.pixelSize: 12; wrapMode: Text.Wrap; Layout.fillWidth: true }
        }
        Text { visible: Updater.managedBy !== ""; text: Updater.managedBy; color: Theme.warn; font.pixelSize: 12; wrapMode: Text.Wrap; Layout.fillWidth: true }
    }
    ColumnLayout {
        visible: d.st === "downloading"
        Layout.fillWidth: true
        spacing: 6
        Rectangle {
            Layout.fillWidth: true
            height: 6
            radius: 3
            color: Theme.line
            Rectangle { width: parent.width * Math.min(1, Updater.done / Math.max(1, Updater.size)); height: parent.height; radius: 3; color: Theme.pink }
        }
        Text {
            text: Theme.bytes(Updater.done) + " / " + Theme.bytes(Updater.size) + (Updater.secondsLeft >= 0 ? " · 还要 " + Math.round(Updater.secondsLeft) + " 秒" : "")
            color: Theme.textFaint; font.pixelSize: 12; font.family: Theme.monoFamily
        }
    }
    RowLayout {
        Layout.fillWidth: true
        Layout.topMargin: 6
        Item { Layout.fillWidth: true }
        HxButton { visible: d.st === "available"; text: "以后再说"; onClicked: d.close() }
        HxButton { visible: d.st === "available"; kind: "primary"; text: "下载并更新"; enabled: Updater.managedBy === ""; onClicked: Updater.download() }
        HxButton { visible: d.st === "downloading"; text: "收起, 在后台下载"; onClicked: d.close() }
        HxButton { visible: d.st === "done"; text: "稍后"; onClicked: d.close() }
        HxButton { visible: d.st === "done"; kind: "primary"; text: "立即重启"; onClicked: Updater.restart() }
        HxButton { visible: d.st === "latest" || d.st === "failed" || d.st === "checking"; kind: "primary"; text: "好"; onClicked: d.close() }
    }
}
