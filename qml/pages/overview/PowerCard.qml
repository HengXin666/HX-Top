// 电源与温度: battery energy and time, then every temperature we can read, each in its level colour
import QtQuick
import QtQuick.Layouts
import HXTop

Card {
    id: card
    property var dev: ({})
    property var drives: []
    readonly property var bat: (dev.bats || []).length ? dev.bats[0] : null
    readonly property bool draining: bat !== null && !bat.charging && bat.state === "放电中"
    readonly property string batLevel: draining && bat.charge !== undefined ? Hx.level("battery", bat.charge) : "normal"
    readonly property string timeText: {
        if (!bat || bat.power === undefined || bat.power < 0.1 || bat.energy === undefined) return ""
        if (bat.charging && bat.energyFull !== undefined) return "约 " + Theme.hoursMin((bat.energyFull - bat.energy) / bat.power) + " 充满"
        return draining ? "约 " + Theme.hoursMin(bat.energy / bat.power) + " 用完" : ""
    }
    readonly property var temps: {
        const out = []
        const c = dev.cpu || {}
        if (c.temp !== undefined) out.push({ label: "处理器", value: c.temp, metric: "cpuTemp", page: "cpu" })
        for (const g of dev.gpus || [])
            if (!g.asleep && g.temp !== undefined) out.push({ label: g.name, value: g.temp, metric: "gpuTemp", page: "gpu" })
        for (const d of drives)
            if (d.temperature_c !== undefined) out.push({ label: d.model || d.device, value: d.temperature_c, metric: "driveTemp", page: "storage" })
        return out
    }

    ColumnLayout {
        anchors { fill: parent; margins: 16 }
        spacing: 8
        PanelHead { title: "电源与温度"; level: (card.dev.status || {}).battery || "normal"; note: card.bat ? card.bat.state : "没有电池"; target: card.bat ? "battery" : "cpu"; Layout.fillWidth: true }
        RowLayout {
            visible: card.bat !== null
            Layout.fillWidth: true
            spacing: 14
            Row {
                spacing: 4
                Layout.fillWidth: true
                Text { id: big; text: card.bat && card.bat.energy !== undefined ? card.bat.energy.toFixed(1) : "—"; color: Theme.levelText(card.batLevel); font.pixelSize: 26; font.bold: true; font.family: Theme.monoFamily }
                Text {
                    anchors.baseline: big.baseline
                    text: "Wh" + (card.bat && card.bat.energyFull !== undefined ? " / " + card.bat.energyFull.toFixed(1) + " Wh 满电" : "") + (card.bat && card.bat.health !== undefined ? " · 新电池的 " + Math.round(card.bat.health * 100) + "%" : "")
                    color: Theme.textFaint
                    font.pixelSize: 12
                }
            }
            Fact { label: card.bat && card.bat.charging ? "充电" : "耗电"; value: card.bat && card.bat.power !== undefined ? card.bat.power.toFixed(1) + " W" : "—" }
            Fact { visible: card.timeText !== ""; label: "时间"; value: card.timeText }
        }
        StackBar {
            visible: card.bat !== null && card.bat.charge !== undefined
            Layout.fillWidth: true
            implicitHeight: 8
            total: 1
            segments: card.bat ? [{ value: card.bat.charge || 0, name: "电量", text: ((card.bat.charge || 0) * 100).toFixed(0) + "%" + (card.bat.energy !== undefined ? " · " + card.bat.energy.toFixed(1) + " Wh" : ""), color: card.draining && Theme.levelRank(card.batLevel) >= 1 ? Theme.levelColor(card.batLevel) : Theme.series.bat }] : []
        }
        Rectangle { visible: card.bat !== null; Layout.fillWidth: true; height: 1; color: Theme.line }
        Repeater {
            model: card.temps.length
            delegate: Item {
                id: t
                required property int index
                readonly property var temp: card.temps[index] || ({})
                readonly property string lv: Hx.level(temp.metric, temp.value)
                Layout.fillWidth: true
                implicitHeight: 22
                RowLayout {
                    anchors.fill: parent
                    spacing: 8
                    LevelDot { level: t.lv }
                    Text { text: t.temp.label; color: Theme.textDim; font.pixelSize: 12; elide: Text.ElideRight; Layout.fillWidth: true }
                    Text { text: (t.temp.value || 0).toFixed(0) + " °C"; color: Theme.levelText(t.lv); font.pixelSize: 13; font.bold: true; font.family: Theme.monoFamily }
                }
                HoverHandler { cursorShape: Qt.PointingHandCursor }
                TapHandler { onTapped: Dialogs.go(t.temp.page) }
            }
        }
        Item { Layout.fillHeight: true }
    }
}
