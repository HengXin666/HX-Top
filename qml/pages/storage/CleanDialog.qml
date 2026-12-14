// 清理这 N 项?: a summary by category (count and size), trash by default, permanent delete only when every item
// allows it; confirming starts the clean and the page shows its progress
import QtQuick
import QtQuick.Layouts
import HXTop

HxDialog {
    id: d
    property bool permanent: false
    readonly property var groups: opened ? Storage.categories.filter(c => c.pickedCount > 0) : []
    kicker: "CLEAN · おそうじ"
    title: "清理这 " + Storage.selectedCount + " 项?"
    mood: "calm"
    onOpened: permanent = false
    Text {
        textFormat: Text.StyledText
        text: Storage.selectedCount + " 处, 合计 <b>" + Theme.bytes(Storage.selectedBytes) + "</b>; " + (d.permanent ? "直接永久删除, 不进回收站" : "默认移到回收站, 可以找回")
        color: d.permanent ? Theme.danger : Theme.textDim
        font.pixelSize: 13
        wrapMode: Text.Wrap
        Layout.fillWidth: true
    }
    Repeater {
        model: d.groups
        delegate: RowLayout {
            required property var modelData
            Layout.fillWidth: true
            spacing: 10
            Text { text: modelData.label; color: Theme.text; font.pixelSize: 13; font.bold: true; Layout.preferredWidth: 90 }
            Text { text: modelData.pickedCount + " / " + modelData.count + " 处"; color: Theme.textFaint; font.pixelSize: 12; font.family: Theme.monoFamily; Layout.fillWidth: true }
            Text { text: Theme.bytes(modelData.pickedBytes); color: Theme.text; font.pixelSize: 13; font.family: Theme.monoFamily }
        }
    }
    Rectangle { Layout.fillWidth: true; height: 1; color: Theme.line }
    Text {
        visible: !d.permanent && Storage.pickedPermanentOnly > 0
        text: "其中 " + Storage.pickedPermanentOnly + " 处是回收站本身, 只能永久删除; 移到回收站时会跳过它"
        color: Theme.warn; font.pixelSize: 12; wrapMode: Text.Wrap; Layout.fillWidth: true
    }
    RowLayout {
        visible: Storage.selectionPermanentOk
        spacing: 8
        Rectangle {
            width: 18; height: 18; radius: 5
            color: d.permanent ? Theme.danger : "transparent"
            border.color: d.permanent ? Theme.danger : Theme.textFaint
            TapHandler { onTapped: d.permanent = !d.permanent }
        }
        Text { text: "直接永久删除, 不进回收站"; color: Theme.textDim; font.pixelSize: 12; TapHandler { onTapped: d.permanent = !d.permanent } }
    }
    Text { text: "每一项删除前再按安全规则核对一次; 每次删除都记在 ~/.local/state/hx-top/clean.log"; color: Theme.textFaint; font.pixelSize: 11; wrapMode: Text.Wrap; Layout.fillWidth: true }
    RowLayout {
        Layout.fillWidth: true
        Layout.topMargin: 6
        Item { Layout.fillWidth: true }
        HxButton { text: "取消"; onClicked: d.close() }
        HxButton { kind: d.permanent ? "danger" : "primary"; text: d.permanent ? "永久删除" : "移到回收站"; onClicked: { Storage.clean(d.permanent); d.close() } }
    }
}
