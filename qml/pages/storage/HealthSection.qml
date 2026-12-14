// 健康: one card per drive, verdict with plain-language reasons and concrete values.
import QtQuick
import QtQuick.Layouts
import HXTop

Item {
    id: root
    required property var health   // HealthService
    implicitHeight: col.implicitHeight
    Component.onCompleted: if (health.drives.length === 0 && !health.busy) health.refresh(false)

    function levelColor(l) { return l === "bad" ? Theme.danger : l === "caution" ? Theme.warn : l === "good" ? Theme.good : Theme.textDim }

    ColumnLayout {
        id: col
        width: parent.width
        spacing: 14

        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            HxButton { kind: "primary"; text: root.health.busy ? "读取中" : "重新读取 SMART"; enabled: !root.health.busy; onClicked: root.health.refresh(true) }
            Text { Layout.fillWidth: true; color: Theme.textDim; font.pixelSize: 12; elide: Text.ElideRight
                   text: root.health.error !== "" ? root.health.error
                        : "来自 UDisks2，无需 root" + (root.health.updatedText ? " · 更新于 " + root.health.updatedText : "") }
        }

        Repeater {
            model: root.health.drives
            Card {
                id: card
                required property var modelData
                Layout.fillWidth: true
                implicitHeight: inner.implicitHeight + 32

                ColumnLayout {
                    id: inner
                    anchors.fill: parent
                    anchors.margins: 16
                    spacing: 10

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 12
                        Rectangle { // verdict badge
                            implicitWidth: 64; implicitHeight: 64; radius: 14
                            color: Qt.tint(root.levelColor(card.modelData.verdict), Qt.rgba(Theme.surface.r, Theme.surface.g, Theme.surface.b, 0.8))
                            Text { anchors.centerIn: parent; text: card.modelData.verdict_text; font.pixelSize: 18; font.weight: Font.DemiBold
                                   color: root.levelColor(card.modelData.verdict) }
                        }
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 2
                            Text { text: card.modelData.model; font.pixelSize: 16; font.weight: Font.DemiBold; color: Theme.text }
                            Text { color: Theme.textDim; font.pixelSize: 12
                                   text: [card.modelData.device, card.modelData.size_text, card.modelData.kind.toUpperCase(),
                                          "固件 " + card.modelData.firmware, "序列号 " + card.modelData.serial].join(" · ") }
                        }
                        Text { visible: card.modelData.temperature_c !== undefined && card.modelData.temperature_c !== null
                               text: Math.round(card.modelData.temperature_c) + " °C"; font.pixelSize: 22; color: Theme.text }
                    }

                    Repeater {
                        model: card.modelData.reasons
                        RowLayout {
                            spacing: 8
                            Layout.fillWidth: true
                            Rectangle { implicitWidth: 6; implicitHeight: 6; radius: 3; color: root.levelColor(modelData.level) }
                            Text { Layout.fillWidth: true; wrapMode: Text.Wrap; text: modelData.text; font.pixelSize: 13; color: Theme.text }
                        }
                    }

                    GridLayout {
                        Layout.fillWidth: true
                        columns: Math.max(2, Math.floor(width / 210))
                        columnSpacing: 10; rowSpacing: 10
                        Repeater {
                            model: card.modelData.rows
                            Rectangle {
                                Layout.fillWidth: true
                                implicitHeight: 54; radius: 10
                                color: Theme.surfaceHi
                                Column {
                                    anchors.fill: parent; anchors.margins: 9; spacing: 3
                                    Text { text: modelData.label; font.pixelSize: 11; color: Theme.textDim }
                                    Text { width: parent.width; elide: Text.ElideRight; text: modelData.value; font.pixelSize: 14
                                           color: modelData.level === "good" ? Theme.text : root.levelColor(modelData.level) }
                                }
                            }
                        }
                    }

                    RowLayout {
                        spacing: 8
                        HxButton { text: "用 smartctl 完整读取 (需要授权)"; enabled: !root.health.busy; onClicked: root.health.readWithSmartctl(card.modelData.device) }
                        Text { color: Theme.textDim; font.pixelSize: 11; text: "数据源 " + card.modelData.source + (card.modelData.selftest_status ? " · 上次自检 " + card.modelData.selftest_status : "") }
                    }
                }
            }
        }
    }
}
