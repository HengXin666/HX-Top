// 磁盘与清理: every real filesystem, an on-demand scan of the home directory with drill-down, and the
// cleanup suggestions with a confirm step (trash by default)
import QtQuick
import QtQuick.Layouts
import HXTop

ColumnLayout {
    id: sec
    spacing: 16
    signal confirmClean()

    SectionHead { title: "磁盘"; note: "每个真实文件系统的用量"; Layout.fillWidth: true }
    Card {
        Layout.fillWidth: true
        Layout.preferredHeight: fsCol.implicitHeight + 20
        ColumnLayout {
            id: fsCol
            anchors { left: parent.left; right: parent.right; top: parent.top; margins: 14 }
            spacing: 0
            Repeater {
                model: Hx.dev.fs || []
                delegate: BarRow {
                    required property var modelData
                    Layout.fillWidth: true
                    name: modelData.mount
                    sub: modelData.device + " · " + modelData.type + (modelData.system ? " · 系统" : " · 数据盘")
                    value: Theme.bytes(modelData.used) + " / " + Theme.bytes(modelData.total) + " · 剩 " + Theme.bytes(modelData.avail)
                    frac: modelData.used / Math.max(1, modelData.total)
                    tint: modelData.full ? Theme.danger : Theme.series.disk
                }
            }
        }
    }

    RowLayout {
        Layout.fillWidth: true
        SectionHead { title: "占用"; note: Storage.state === "done" ? Storage.summary : "只算这一个文件系统, 点一行进去看"; Layout.fillWidth: true }
        HxButton { visible: Storage.state === "scanning"; text: "停止"; onClicked: Storage.cancel() }
        HxButton { visible: Storage.state === "done"; text: "重新扫描"; onClicked: Storage.scan() }
    }
    Card {
        Layout.fillWidth: true
        Layout.preferredHeight: Storage.state === "idle" ? 150 : useCol.implicitHeight + 28
        ColumnLayout {
            anchors.centerIn: parent
            visible: Storage.state === "idle"
            spacing: 10
            Text { text: "还没扫描主目录"; color: Theme.text; font.pixelSize: 15; font.bold: true; Layout.alignment: Qt.AlignHCenter }
            Text { text: "只读文件大小, 不改动任何东西; 扫完会列出占用最多的目录和能安全清掉的缓存"; color: Theme.textFaint; font.pixelSize: 12; Layout.alignment: Qt.AlignHCenter }
            HxButton { kind: "primary"; text: "开始扫描"; Layout.alignment: Qt.AlignHCenter; onClicked: Storage.scan() }
            Text { visible: Storage.note !== ""; text: Storage.note; color: Theme.danger; font.pixelSize: 12; Layout.alignment: Qt.AlignHCenter }
        }
        ColumnLayout {
            id: useCol
            visible: Storage.state !== "idle"
            anchors { left: parent.left; right: parent.right; top: parent.top; margins: 14 }
            spacing: 0
            Text { visible: Storage.state === "scanning"; text: Storage.progress.text || "扫描中…"; color: Theme.textDim; font.pixelSize: 12; Layout.bottomMargin: 6 }
            Flow {
                visible: Storage.state === "done"
                Layout.fillWidth: true
                Layout.bottomMargin: 6
                spacing: 6
                Repeater {
                    model: Storage.crumbs
                    delegate: Text {
                        required property var modelData
                        required property int index
                        text: (index ? "/ " : "") + modelData.name
                        color: index === Storage.crumbs.length - 1 ? Theme.text : Theme.pinkInk
                        font.pixelSize: 12
                        font.bold: index === Storage.crumbs.length - 1
                        TapHandler { onTapped: Storage.enter(modelData.id) }
                    }
                }
            }
            Repeater {
                model: Storage.state === "scanning" ? (Storage.progress.top || []) : Storage.children
                delegate: Item {
                    required property var modelData
                    Layout.fillWidth: true
                    implicitHeight: 48
                    BarRow {
                        anchors.fill: parent
                        name: modelData.name
                        sub: modelData.files !== undefined ? Math.round(modelData.files) + " 个文件" + (modelData.unreadable ? " · 有内容读不了" : "") : ""
                        value: Theme.bytes(modelData.bytes)
                        frac: modelData.frac
                        tint: Theme.series.disk
                    }
                    TapHandler { enabled: modelData.hasChildren === true; onTapped: Storage.enter(modelData.id) }
                    HoverHandler { cursorShape: modelData.hasChildren ? Qt.PointingHandCursor : Qt.ArrowCursor }
                }
            }
        }
    }

    RowLayout {
        Layout.fillWidth: true
        SectionHead {
            title: "可清理"
            note: Storage.state !== "done" ? "扫描完就列出来" : Storage.suggesting ? "正在核对…" : "按规则表找到的缓存和残留"
            Layout.fillWidth: true
        }
        Text { visible: Storage.selectedCount > 0; text: "已选 " + Storage.selectedCount + " 项 · " + Theme.bytes(Storage.selectedBytes); color: Theme.textDim; font.pixelSize: 12; font.family: Theme.monoFamily }
        HxButton { kind: "primary"; enabled: Storage.selectedCount > 0; text: "清理所选"; onClicked: cleanDialog.open() }
    }
    Text { visible: Storage.note !== "" && Storage.state === "done"; text: Storage.note; color: Theme.good; font.pixelSize: 12 }
    Repeater {
        model: Storage.categories
        delegate: Card {
            required property var modelData
            Layout.fillWidth: true
            Layout.preferredHeight: catCol.implicitHeight + 24
            ColumnLayout {
                id: catCol
                anchors { left: parent.left; right: parent.right; top: parent.top; margins: 14 }
                spacing: 2
                RowLayout {
                    Text { text: modelData.label; color: Theme.text; font.pixelSize: 14; font.bold: true }
                    Text { text: modelData.items.length + " 处 · " + Theme.bytes(modelData.total); color: Theme.textFaint; font.pixelSize: 12; font.family: Theme.monoFamily }
                }
                Repeater {
                    model: modelData.items
                    delegate: Item {
                        required property var modelData
                        Layout.fillWidth: true
                        implicitHeight: 50
                        RowLayout {
                            anchors.fill: parent
                            spacing: 10
                            Rectangle {
                                visible: !modelData.infoOnly
                                width: 18; height: 18; radius: 5
                                color: modelData.selected ? Theme.pink : "transparent"
                                border.color: modelData.selected ? Theme.pink : Theme.textFaint
                                Text { anchors.centerIn: parent; visible: modelData.selected; text: "✓"; color: Theme.textOnPink; font.pixelSize: 12; font.bold: true }
                            }
                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 1
                                RowLayout {
                                    Text { text: modelData.title; color: Theme.text; font.pixelSize: 13; font.bold: true }
                                    Chip { text: modelData.riskLabel; tint: modelData.risk === "low" ? Theme.good : modelData.risk === "mid" ? Theme.warn : Theme.danger }
                                    Chip { text: modelData.back; tint: Theme.sky }
                                }
                                Text { text: modelData.path + (modelData.note ? " · " + modelData.note : ""); color: Theme.textFaint; font.pixelSize: 11; font.family: Theme.monoFamily; elide: Text.ElideMiddle; Layout.fillWidth: true }
                            }
                            Text { text: Theme.bytes(modelData.bytes); color: Theme.text; font.pixelSize: 13; font.bold: true; font.family: Theme.monoFamily }
                        }
                        TapHandler { onTapped: Storage.toggle(modelData.id) }
                        HoverHandler { cursorShape: modelData.infoOnly ? Qt.ArrowCursor : Qt.PointingHandCursor }
                    }
                }
            }
        }
    }
    Text { visible: Storage.state === "done" && !Storage.suggesting && Storage.categories.length === 0; text: "没找到能安全清掉的东西"; color: Theme.textFaint; font.pixelSize: 13 }
    Item { height: 8 }

    CleanDialog { id: cleanDialog }
}
