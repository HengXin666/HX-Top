// About HX-Top: what it is, who made it, the mascot, the licence, updates
import QtQuick
import QtQuick.Layouts
import HXTop

HxDialog {
    id: d
    kicker: "ABOUT · について"
    title: "HX-Top " + AppInfo.version
    mood: "happy"
    Text { text: "看看电脑在忙什么, 哪些进程该处理, 空间去了哪"; color: Theme.textDim; font.pixelSize: 13; wrapMode: Text.Wrap; Layout.fillWidth: true }
    Repeater {
        model: [["作者", "HengXin666"], ["看板娘", "HXLoLi 博客的看板娘"], ["许可", "GPL-3.0-or-later"], ["技术", "C++20 · Qt 6 / QML"]]
        delegate: RowLayout {
            required property var modelData
            Text { text: modelData[0]; color: Theme.textFaint; font.pixelSize: 12; Layout.preferredWidth: 56 }
            Text { text: modelData[1]; color: Theme.text; font.pixelSize: 12 }
        }
    }
    RowLayout {
        spacing: 8
        Rectangle {
            width: 18; height: 18; radius: 5
            color: Updater.autoCheck ? Theme.pink : "transparent"
            border.color: Updater.autoCheck ? Theme.pink : Theme.textFaint
            TapHandler { onTapped: Updater.autoCheck = !Updater.autoCheck }
        }
        Text { text: "启动时检查更新"; color: Theme.textDim; font.pixelSize: 12; TapHandler { onTapped: Updater.autoCheck = !Updater.autoCheck } }
    }
    RowLayout {
        Layout.fillWidth: true
        Layout.topMargin: 6
        HxButton { text: "项目主页"; onClicked: Qt.openUrlExternally("https://github.com/HengXin666/HX-Top") }
        Item { Layout.fillWidth: true }
        HxButton { text: "检查更新"; onClicked: { d.close(); Updater.check(false) } }
        HxButton { kind: "primary"; text: "好"; onClicked: d.close() }
    }
}
