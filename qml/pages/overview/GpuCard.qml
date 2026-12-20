// 显卡: VRAM first, then power, temperature, clock and how busy it is; a sleeping card is left asleep
import QtQuick
import QtQuick.Layouts
import HXTop

Card {
    id: card
    property var dev: ({})
    readonly property var g: (dev.gpus || []).length ? dev.gpus[dev.gpus.length - 1] : null
    readonly property bool live: g !== null && !g.asleep
    readonly property bool hasVram: live && g.vramUsed !== undefined && g.vramTotal > 0
    readonly property string vramLevel: hasVram ? Hx.level("vramUsed", g.vramUsed / g.vramTotal) : "normal"

    ColumnLayout {
        anchors { fill: parent; margins: 16 }
        spacing: 8
        PanelHead { title: "显卡"; level: (card.dev.status || {}).gpu || "normal"; note: card.g ? card.g.name : ""; target: "gpu"; Layout.fillWidth: true }
        Text {
            visible: !card.live
            text: card.g === null ? "没有找到显卡" : "显卡在休眠, 不去唤醒它"
            color: Theme.textFaint
            font.pixelSize: 13
        }
        Row {
            visible: card.hasVram
            spacing: 4
            Text { id: big; text: card.hasVram ? Theme.bytes(card.g.vramUsed).split(" ")[0] : ""; color: Theme.levelText(card.vramLevel); font.pixelSize: 26; font.bold: true; font.family: Theme.monoFamily }
            Text { text: card.hasVram ? Theme.bytes(card.g.vramUsed).split(" ")[1] + " 显存 / " + Theme.bytes(card.g.vramTotal) : ""; color: Theme.textFaint; font.pixelSize: 12; anchors.baseline: big.baseline }
        }
        StackBar {
            visible: card.hasVram
            Layout.fillWidth: true
            implicitHeight: 8
            total: card.hasVram ? card.g.vramTotal : 1
            totalText: card.hasVram ? "共 " + Theme.bytes(card.g.vramTotal) : ""
            segments: card.hasVram ? [{ value: card.g.vramUsed, name: "显存已用", text: Theme.bytes(card.g.vramUsed) + " (" + (card.g.vramUsed / Math.max(card.g.vramTotal, 1) * 100).toFixed(0) + "%)", color: Theme.levelRank(card.vramLevel) >= 2 ? Theme.levelColor(card.vramLevel) : Theme.series.gpu }] : []
        }
        RowLayout {
            visible: card.live
            Layout.fillWidth: true
            spacing: 14
            Fact { label: "功耗"; value: card.live && card.g.power !== undefined ? card.g.power.toFixed(0) + " W" : "—" }
            Fact { label: "温度"; value: card.live && card.g.temp !== undefined ? card.g.temp.toFixed(0) + " °C" : "—"; level: card.live && card.g.temp !== undefined ? Hx.level("gpuTemp", card.g.temp) : "normal" }
            Fact { label: "频率"; value: card.live && card.g.clock !== undefined ? (card.g.clock / 1e6).toFixed(0) + " MHz" : "—" }
            Fact { label: "忙"; value: card.live && card.g.usage !== undefined ? Math.round(card.g.usage * 100) + "%" : "—"; level: card.live && card.g.usage !== undefined ? Hx.level("gpuBusy", card.g.usage) : "normal" }
            Item { Layout.fillWidth: true }
        }
        Chart {
            visible: card.live
            Layout.fillWidth: true
            Layout.fillHeight: true
            lineWidth: 1.5
            lines: card.g ? [{ key: "gpu:" + card.g.id, name: "显卡占用", series: "gpu", main: true }] : []
        }
        Item { Layout.fillHeight: true; visible: !card.live }
    }
}
