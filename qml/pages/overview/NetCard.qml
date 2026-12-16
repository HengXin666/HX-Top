// 网络: down and up now with 85 s of history, and the programs moving the most TCP bytes
import QtQuick
import QtQuick.Layouts
import HXTop

Card {
    id: card
    property var dev: ({})
    property bool shown
    readonly property real rx: (dev.nics || []).reduce((s, x) => s + (x.a || 0), 0)
    readonly property real tx: (dev.nics || []).reduce((s, x) => s + (x.b || 0), 0)
    readonly property var talkers: talkersService.data || []

    TalkersService { id: talkersService; active: card.shown }

    ColumnLayout {
        anchors { fill: parent; margins: 16 }
        spacing: 8
        PanelHead { title: "网络"; level: (card.dev.status || {}).network || "normal"; note: (card.dev.nics || []).length + " 个网卡"; target: "network"; Layout.fillWidth: true }
        RowLayout {
            Layout.fillWidth: true
            spacing: 14
            Rate { label: "下行"; value: card.rx; swatch: Theme.series.net }
            Rate { label: "上行"; value: card.tx; swatch: Theme.series.up }
            Item { Layout.fillWidth: true }
        }
        Chart {
            Layout.fillWidth: true
            Layout.preferredHeight: 56
            showGrid: false
            max: 0
            lineWidth: 1.5
            lines: [{ key: "tx", series: "up", main: false }, { key: "rx", series: "net", main: true }]
        }
        Text { text: "收发最多的程序 · 按 TCP 连接, 每 5 秒"; color: Theme.textFaint; font.pixelSize: 11 }
        Repeater {
            model: card.talkers.slice(0, 4)
            delegate: RowLayout {
                required property var modelData
                Layout.fillWidth: true
                spacing: 8
                Text { text: modelData.name; color: Theme.text; font.pixelSize: 12; font.bold: true; elide: Text.ElideRight; Layout.fillWidth: true }
                Text { text: "↓ " + Theme.rate(modelData.rx); color: Theme.textDim; font.pixelSize: 11; font.family: Theme.monoFamily }
                Text { text: "↑ " + Theme.rate(modelData.tx); color: Theme.textFaint; font.pixelSize: 11; font.family: Theme.monoFamily }
            }
        }
        Text {
            visible: card.talkers.length === 0
            text: talkersService.error !== "" ? "读不到连接: " + talkersService.error : "最近 5 秒没有程序在收发"
            color: Theme.textFaint
            font.pixelSize: 12
        }
        Item { Layout.fillHeight: true }
    }

    component Rate: Row {
        property string label
        property real value
        property color swatch
        spacing: 6
        Rectangle { width: 3; height: 26; radius: 1; color: parent.swatch; anchors.verticalCenter: parent.verticalCenter }
        Fact { label: parent.label; value: Theme.rate(parent.value) }
    }
}
