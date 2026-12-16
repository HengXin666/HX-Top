// 处理器: busy cores of all threads, clock, temperature and load, an 85 s chart with the high line, a heat strip per thread
import QtQuick
import QtQuick.Layouts
import HXTop

Card {
    id: card
    property var dev: ({})
    readonly property var cpu: dev.cpu || ({})
    readonly property int n: cpu.count || 0
    readonly property real high: Hx.threshold("cpuBusy").high || 0.8

    ColumnLayout {
        anchors { fill: parent; margins: 16 }
        spacing: 8
        PanelHead { title: "处理器"; level: (card.dev.status || {}).cpu || "normal"; note: card.cpu.name || ""; target: "cpu"; Layout.fillWidth: true }
        RowLayout {
            Layout.fillWidth: true
            spacing: 18
            Row {
                spacing: 4
                Text { id: big; text: (card.cpu.cores || 0).toFixed(1); color: Theme.levelText(Hx.level("cpuBusy", card.dev.cpuRecent || 0)); font.pixelSize: 30; font.bold: true; font.family: Theme.monoFamily }
                Text { text: "/ " + card.n + " 核在忙"; color: Theme.textFaint; font.pixelSize: 12; anchors.baseline: big.baseline }
            }
            Item { Layout.fillWidth: true }
            Fact { label: "频率"; value: card.cpu.ghz !== undefined ? card.cpu.ghz.toFixed(2) + " GHz" : "—" }
            Fact { label: "温度"; value: card.cpu.temp !== undefined ? card.cpu.temp.toFixed(0) + " °C" : "—"; level: card.cpu.temp !== undefined ? Hx.level("cpuTemp", card.cpu.temp) : "normal" }
            Fact { label: "负载 1/5/15 分"; value: (card.cpu.load1 || 0).toFixed(1) + " " + (card.cpu.load5 || 0).toFixed(1) + " " + (card.cpu.load15 || 0).toFixed(1) }
            Fact { label: "84 秒峰值"; value: { card.cpu; return (Hx.peak("cpu") / 100 * card.n).toFixed(1) + " 核" } }
        }
        Chart {
            Layout.fillWidth: true
            Layout.fillHeight: true
            lines: [{ key: "gpu", series: "gpu", main: false }, { key: "cpu", series: "cpu", main: true }]
            marks: [{ v: card.high * 100, color: Theme.levelHigh }]
        }
        RowLayout {
            Layout.fillWidth: true
            Text { text: "84 秒前"; color: Theme.textFaint; font.pixelSize: 10 }
            Item { Layout.fillWidth: true }
            Rectangle { width: 8; height: 2; color: Theme.series.cpu }
            Text { text: "处理器"; color: Theme.textFaint; font.pixelSize: 10 }
            Rectangle { width: 8; height: 2; color: Theme.series.gpu }
            Text { text: "显卡"; color: Theme.textFaint; font.pixelSize: 10 }
            Text { text: "虚线: 警戒线 " + (card.high * card.n).toFixed(1) + " 核"; color: Theme.levelHigh; font.pixelSize: 10 }
            Item { Layout.fillWidth: true }
            Text { text: "现在"; color: Theme.textFaint; font.pixelSize: 10 }
        }
        HeatStrip {
            Layout.fillWidth: true
            Layout.preferredHeight: rows * 14 + (rows - 1) * gap
            values: card.cpu.threads || []
            levels: card.cpu.levels || []
        }
        Text {
            Layout.fillWidth: true
            text: "每格一个线程, 越深越忙, 橙色是满载 · " + (card.cpu.fullThreads || 0) + " 个满载 · " + (card.cpu.idleThreads || 0) + " 个几乎闲着"
            color: Theme.textFaint
            font.pixelSize: 11
            elide: Text.ElideRight
        }
    }
}
