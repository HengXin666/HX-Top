// 磁盘与清理: every real filesystem, an on-demand scan of the home directory with drill-down, and the
// cleanup suggestions with a confirm step (trash by default)
import QtQuick
import QtQuick.Layouts
import HXTop

ColumnLayout {
    id: sec
    spacing: 16
    signal confirmClean()
    // headless screenshots scroll the page down to 可清理
    signal scrollTo(real y)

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
        id: cleanHead
        Layout.fillWidth: true
        spacing: 12
        SectionHead {
            title: "可清理"
            note: Storage.state !== "done" ? "扫描完就列出来" : Storage.suggesting ? "正在核对…" : "按类折叠, 点标题展开; 勾类别就是整类"
            Layout.fillWidth: true
        }
        Row {
            visible: Storage.selectableCount > 0
            spacing: 6
            HxCheck { check: Storage.allState; anchors.verticalCenter: parent.verticalCenter; onToggled: on => Storage.selectAll(on) }
            Text {
                text: "全选"; color: Theme.text; font.pixelSize: 13; anchors.verticalCenter: parent.verticalCenter
                TapHandler { onTapped: Storage.selectAll(Storage.allState !== "all") }
            }
        }
        Text {
            visible: Storage.selectedCount > 0
            text: "全不选"; color: Theme.pinkInk; font.pixelSize: 13
            TapHandler { onTapped: Storage.selectAll(false) }
            HoverHandler { cursorShape: Qt.PointingHandCursor }
        }
        Text {
            visible: Storage.selectableCount > 0
            text: "已选 " + Storage.selectedCount + " / " + Storage.selectableCount + " 项 · " + Theme.bytes(Storage.selectedBytes)
            color: Storage.selectedCount > 0 ? Theme.text : Theme.textFaint; font.pixelSize: 12; font.family: Theme.monoFamily
        }
        HxButton { kind: "primary"; enabled: Storage.selectedCount > 0 && Storage.cleanState !== "cleaning"; text: "清理所选"; onClicked: cleanDialog.open() }
    }

    CleanProgress { Layout.fillWidth: true; visible: Storage.cleanState !== "idle" }

    Text { visible: Storage.note !== "" && Storage.state === "done"; text: Storage.note; color: Theme.good; font.pixelSize: 12 }
    Repeater {
        model: Storage.categories
        delegate: Card {
            id: cat
            required property var modelData
            Layout.fillWidth: true
            Layout.preferredHeight: catCol.implicitHeight + 12
            ColumnLayout {
                id: catCol
                anchors { left: parent.left; right: parent.right; top: parent.top; margins: 6; leftMargin: 14; rightMargin: 14 }
                spacing: 0
                // the category: fold / open, pick the whole group, its total and what is picked in it
                Item {
                    Layout.fillWidth: true
                    implicitHeight: 46
                    RowLayout {
                        anchors.fill: parent
                        spacing: 10
                        Text {
                            text: "›"
                            color: Theme.textDim
                            font.pixelSize: 18
                            font.bold: true
                            rotation: cat.modelData.expanded ? 90 : 0
                            Layout.preferredWidth: 12
                            horizontalAlignment: Text.AlignHCenter
                            Behavior on rotation { NumberAnimation { duration: Theme.durFast } }
                        }
                        HxCheck {
                            visible: cat.modelData.selectable > 0
                            check: cat.modelData.check
                            onToggled: on => Storage.setCategory(cat.modelData.key, on)
                        }
                        Text { text: cat.modelData.label; color: Theme.text; font.pixelSize: 14; font.bold: true }
                        Text { text: cat.modelData.count + " 处 · " + cat.modelData.rules.length + " 种"; color: Theme.textFaint; font.pixelSize: 12 }
                        Item { Layout.fillWidth: true }
                        Text {
                            text: cat.modelData.selectable === 0 ? "只看不清" : cat.modelData.pickedCount > 0 ? "已选 " + cat.modelData.pickedCount + " 处 · " + Theme.bytes(cat.modelData.pickedBytes) : "未选"
                            color: cat.modelData.pickedCount > 0 ? Theme.pinkInk : Theme.textFaint
                            font.pixelSize: 12
                            font.family: Theme.monoFamily
                        }
                        Text { text: Theme.bytes(cat.modelData.total); color: Theme.text; font.pixelSize: 14; font.bold: true; font.family: Theme.monoFamily; Layout.preferredWidth: 90; horizontalAlignment: Text.AlignRight }
                    }
                    // the check box takes its own taps; the rest of the row folds and opens
                    TapHandler { onTapped: Storage.toggleExpanded(cat.modelData.key) }
                    HoverHandler { cursorShape: Qt.PointingHandCursor }
                }
                Repeater {
                    model: cat.modelData.expanded ? cat.modelData.rules : []
                    delegate: ColumnLayout {
                        id: rule
                        required property var modelData
                        Layout.fillWidth: true
                        spacing: 0
                        readonly property bool many: modelData.count > 1
                        Rectangle { Layout.fillWidth: true; height: 1; color: Theme.line }
                        // a rule with several places gets its own line to pick them together
                        Item {
                            visible: rule.many
                            Layout.fillWidth: true
                            implicitHeight: 38
                            RowLayout {
                                anchors { fill: parent; leftMargin: 22 }
                                spacing: 10
                                HxCheck { visible: !rule.modelData.infoOnly; check: rule.modelData.check; onToggled: on => Storage.setRule(cat.modelData.key, rule.modelData.id, on) }
                                Text { text: rule.modelData.title; color: Theme.text; font.pixelSize: 13; font.bold: true }
                                Text { text: rule.modelData.count + " 处"; color: Theme.textFaint; font.pixelSize: 12 }
                                Chip { visible: rule.modelData.items.length > 0; text: rule.modelData.items.length ? rule.modelData.items[0].riskLabel : ""; tint: rule.modelData.items.length && rule.modelData.items[0].risk === "low" ? Theme.good : rule.modelData.items.length && rule.modelData.items[0].risk === "mid" ? Theme.warn : Theme.danger }
                                Chip { visible: rule.modelData.items.length > 0; text: rule.modelData.items.length ? rule.modelData.items[0].back : ""; tint: Theme.sky }
                                Text { text: rule.modelData.what; color: Theme.textFaint; font.pixelSize: 11; elide: Text.ElideRight; Layout.fillWidth: true }
                                Text { text: Theme.bytes(rule.modelData.bytes); color: Theme.textDim; font.pixelSize: 13; font.bold: true; font.family: Theme.monoFamily; Layout.preferredWidth: 90; horizontalAlignment: Text.AlignRight }
                            }
                        }
                        Repeater {
                            model: rule.modelData.items
                            delegate: Item {
                                required property var modelData
                                Layout.fillWidth: true
                                // under a rule line the chips are on that line; each place is one short row
                                implicitHeight: rule.many ? 32 : 46
                                RowLayout {
                                    anchors { fill: parent; leftMargin: rule.many ? 50 : 22 }
                                    spacing: 10
                                    HxCheck { visible: !modelData.infoOnly; check: modelData.selected ? "all" : "none"; onToggled: Storage.toggle(modelData.id) }
                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        spacing: 1
                                        RowLayout {
                                            visible: !rule.many
                                            Text { text: modelData.title; color: Theme.text; font.pixelSize: 13; font.bold: true }
                                            Chip { text: modelData.riskLabel; tint: modelData.risk === "low" ? Theme.good : modelData.risk === "mid" ? Theme.warn : Theme.danger }
                                            Chip { text: modelData.back; tint: Theme.sky }
                                        }
                                        Text { text: modelData.path + (modelData.note ? " · " + modelData.note : ""); color: rule.many ? Theme.textDim : Theme.textFaint; font.pixelSize: rule.many ? 12 : 11; font.family: Theme.monoFamily; elide: Text.ElideMiddle; Layout.fillWidth: true }
                                    }
                                    Text { text: Theme.bytes(modelData.bytes); color: Theme.text; font.pixelSize: 13; font.family: Theme.monoFamily; Layout.preferredWidth: 90; horizontalAlignment: Text.AlignRight }
                                }
                                TapHandler { onTapped: Storage.toggle(modelData.id) }
                                HoverHandler { cursorShape: modelData.infoOnly ? Qt.ArrowCursor : Qt.PointingHandCursor }
                            }
                        }
                    }
                }
            }
        }
    }
    Text { visible: Storage.state === "done" && !Storage.suggesting && Storage.categories.length === 0; text: "没找到能安全清掉的东西"; color: Theme.textFaint; font.pixelSize: 13 }
    Item { height: 8 }

    CleanDialog { id: cleanDialog }
    // HX_TOP_STORAGE_DEMO=confirm opens the confirm step once everything is picked (headless screenshots)
    Connections {
        target: Storage
        function onChanged() {
            const demo = AppInfo.demo("storage")
            if (["folded", "groups", "clean", "confirm"].indexOf(demo) < 0 || sec.demoAsked || Storage.selectedCount === 0)
                return
            sec.demoAsked = true
            demoScroll.start()
            if (demo === "confirm")
                cleanDialog.open()
        }
    }
    property bool demoAsked: false
    Timer { id: demoScroll; interval: 600; onTriggered: sec.scrollTo(cleanHead.y - 8) }
}
