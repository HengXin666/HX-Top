// 内存: what is used, what is cache the system gives back on demand, what is free; swap and how fast it is written
import QtQuick
import QtQuick.Layouts
import HXTop

Card {
    id: card
    property var dev: ({})
    readonly property var mem: dev.mem || ({})
    readonly property real total: mem.total || 0
    readonly property real used: mem.used || 0
    readonly property real cache: Math.min(mem.cached || 0, mem.avail || 0)
    readonly property real free: Math.max(0, (mem.avail || 0) - cache)
    readonly property string availLevel: total > 0 ? Hx.level("memAvail", (mem.avail || 0) / total) : "normal"
    readonly property string swapLevel: Hx.level("swapOut", mem.swapOut || 0)
    readonly property color usedColor: Theme.levelRank(availLevel) >= 2 ? Theme.levelColor(availLevel) : Theme.series.mem

    ColumnLayout {
        anchors { fill: parent; margins: 16 }
        spacing: 8
        PanelHead { title: "内存"; level: (card.dev.status || {}).memory || "normal"; note: "可用 = 空闲 + 可回收的缓存"; target: "memory"; Layout.fillWidth: true }
        Row {
            spacing: 4
            Text { id: big; text: Theme.bytes(card.used).split(" ")[0]; color: Theme.levelText(card.availLevel); font.pixelSize: 30; font.bold: true; font.family: Theme.monoFamily }
            Text { text: Theme.bytes(card.used).split(" ")[1] + " 已用 / " + Theme.bytes(card.total); color: Theme.textFaint; font.pixelSize: 12; anchors.baseline: big.baseline }
        }
        StackBar {
            Layout.fillWidth: true
            implicitHeight: 12
            total: card.total
            demoKey: "mem"
            totalText: "空闲  " + Theme.bytes(card.free) + "\n共 " + Theme.bytes(card.total)
            segments: [{ value: card.used, color: card.usedColor, name: "已用", text: Theme.bytes(card.used) + " (" + (card.used / Math.max(card.total, 1) * 100).toFixed(0) + "%)" },
                       { value: card.cache, color: Theme.soft(Theme.series.mem, 0.38), name: "缓存", text: Theme.bytes(card.cache) }]
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: 14
            Key { swatch: card.usedColor; label: "已用"; value: Theme.bytes(card.used) }
            Key { swatch: Theme.soft(Theme.series.mem, 0.38); label: "缓存"; value: Theme.bytes(card.cache) }
            Key { swatch: Theme.surfaceHi; label: "空闲"; value: Theme.bytes(card.free) }
            Item { Layout.fillWidth: true }
        }
        Rectangle { Layout.fillWidth: true; height: 1; color: Theme.line; Layout.topMargin: 2 }
        RowLayout {
            Layout.fillWidth: true
            spacing: 10
            Text { text: "交换"; color: Theme.textFaint; font.pixelSize: 12 }
            StackBar {
                Layout.fillWidth: true
                implicitHeight: 6
                total: card.mem.swapTotal || 1
                totalText: "共 " + Theme.bytes(card.mem.swapTotal || 0)
                segments: [{ value: card.mem.swapUsed || 0, color: Theme.series.swap, name: "交换区已用", text: Theme.bytes(card.mem.swapUsed || 0) }]
            }
            Text { text: Theme.bytes(card.mem.swapUsed || 0) + " / " + Theme.bytes(card.mem.swapTotal || 0); color: Theme.textDim; font.pixelSize: 12; font.family: Theme.monoFamily }
        }
        Text {
            text: (card.mem.swapOut || 0) >= 1024 ? "正在换出 " + Theme.rate(card.mem.swapOut) + (Theme.levelRank(card.swapLevel) >= 2 ? ", 内存不够用了" : "") : "没有在换出"
            color: Theme.levelRank(card.swapLevel) >= 1 ? Theme.levelColor(card.swapLevel) : Theme.textFaint
            font.pixelSize: 11
        }
        Chart {
            Layout.fillWidth: true
            Layout.fillHeight: true
            lineWidth: 1.5
            lines: [{ key: "mem", name: "已用", series: "mem", main: true }]
        }
    }

    component Key: Row {
        property color swatch
        property string label
        property string value
        spacing: 5
        Rectangle { width: 8; height: 8; radius: 2; color: parent.swatch; border.color: Theme.line; anchors.verticalCenter: parent.verticalCenter }
        Text { text: parent.label; color: Theme.textFaint; font.pixelSize: 11; anchors.verticalCenter: parent.verticalCenter }
        Text { text: parent.value; color: Theme.text; font.pixelSize: 12; font.bold: true; font.family: Theme.monoFamily; anchors.verticalCenter: parent.verticalCenter }
    }
}
