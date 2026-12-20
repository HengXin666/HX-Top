// 历史: CPU and memory over the chosen range from the on-disk history, the recorded Top snapshots, and the
// top processes of the moment you click on a chart or in the list
import QtQuick
import QtQuick.Layouts
import HXTop
import HxUi as Ui

Item {
    id: page
    property var entry
    property bool shown
    property real pickedT: 0
    readonly property var d: svc.data || ({})
    readonly property var snaps: d.snaps || []
    readonly property var timer: d.timer || ({})
    // until one is clicked: the busiest moment of the range, which is usually what the page is opened for
    readonly property var hottest: snaps.reduce((b, s) => !b || s.cpu > b.cpu ? s : b, null)
    readonly property var picked: svc.data && (pickedT > 0 || hottest) ? svc.snapshot(pickedT > 0 ? pickedT : hottest.t) : ({})
    // HX_TOP_HOVER_DEMO=history@<0..1> pins the CPU chart's readout for screenshots
    readonly property real demoAt: { const m = AppInfo.demo("hover").split("@"); return m[0] === "history" ? parseFloat(m[1]) : -1 }
    readonly property var ranges: [
        { key: "3600", label: "1 小时" },
        { key: "21600", label: "6 小时" },
        { key: "86400", label: "24 小时" },
        { key: "604800", label: "7 天" }
    ]

    HistoryService { id: svc; active: page.shown }

    function clock(t, withDate) {
        return Qt.formatDateTime(new Date(t * 1000), withDate ? "MM-dd hh:mm:ss" : "hh:mm:ss")
    }
    function slotLabel(i) {
        const t = (d.times || [])[i]
        if (t === undefined) return ""
        const s = Qt.formatDateTime(new Date(t), svc.rangeSecs > 86400 ? "MM-dd hh:mm" : "hh:mm")
        return (d.gaps || [])[i] ? s + " · 未记录" : s
    }
    // the snapshot in that slot with the most CPU, else the nearest one
    function pickSlot(i) {
        if (i < 0 || !snaps.length) return
        let best = null
        for (const s of snaps)
            if (s.slot === i && (!best || s.cpu > best.cpu)) best = s
        if (!best) {
            const t = ((d.times || [])[i] || 0) / 1000
            for (const s of snaps)
                if (!best || Math.abs(s.t - t) < Math.abs(best.t - t)) best = s
        }
        if (best) pickedT = best.t
    }
    function cores(v) { return (v || 0).toFixed(v >= 10 ? 1 : 2) + " 核" }
    // the newest slot that holds a record: the current minute is still being collected, and the window may
    // have been closed, so the chart's own "latest value" would read 0 there
    readonly property int lastRec: {
        const g = d.gaps || []
        for (let i = g.length - 1; i >= 0; --i)
            if (!g[i]) return i
        return -1
    }

    Flickable {
        anchors.fill: parent
        contentHeight: col.implicitHeight
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        ColumnLayout {
            id: col
            width: parent.width
            spacing: 14
            PageHeader { entry: page.entry; subtitle: "刚才是谁吃满了处理器: 每分钟的负载, 和每一刻最忙的进程" }
            RowLayout {
                Layout.fillWidth: true
                spacing: 12
                Segmented {
                    options: page.ranges
                    current: String(svc.rangeSecs)
                    onPicked: k => { svc.rangeSecs = parseInt(k); page.pickedT = 0 }
                }
                Text {
                    Layout.fillWidth: true
                    text: page.timer.active
                          ? "HX-Top 开着时每分钟记一份, 处理器越过警戒线时立刻补记; 关掉后由后台定时器每 " + (page.timer.every || 60) + " 秒记一次"
                          : "HX-Top 开着 (含最小化) 时每分钟记一份, 处理器越过警戒线时立刻补记; 关掉后不记录"
                    color: Theme.textDim
                    font.pixelSize: 12
                    wrapMode: Text.WordWrap
                }
                HxButton {
                    kind: page.timer.active ? "secondary" : "primary"
                    text: page.timer.active ? "关闭后台记录" : "关掉时也记录"
                    onClicked: svc.setTimer(!page.timer.active)
                }
            }
            Card {
                Layout.fillWidth: true
                Layout.preferredHeight: cpuCol.implicitHeight + 32
                ColumnLayout {
                    id: cpuCol
                    anchors { fill: parent; margins: 16 }
                    spacing: 6
                    RowLayout {
                        Text { text: "处理器"; color: Theme.text; font.pixelSize: 15; font.bold: true }
                        Text { text: "忙碌的核, 每格取峰值与均值 · 点一下看那一刻最忙的进程"; color: Theme.textFaint; font.pixelSize: 11; Layout.fillWidth: true; elide: Text.ElideRight }
                    }
                    Legend {
                        items: [
                            { name: "峰值", color: Theme.series.cpu, value: page.lastRec >= 0 ? cpuChart.label(page.d.cpuMax[page.lastRec]) : "" },
                            { name: "均值", color: Theme.violet, value: page.lastRec >= 0 ? cpuChart.label(page.d.cpuAvg[page.lastRec]) : "" }
                        ]
                    }
                    Ui.AreaChart {
                        id: cpuChart
                        Layout.fillWidth: true
                        legend: false
                        hoverIndex: page.demoAt >= 0 ? Math.round(page.demoAt * (capacity - 1)) : -1
                        chartHeight: 150
                        capacity: (page.d.cpuMax || []).length
                        // the scale follows the busiest minute (at least one core), not the thread count: a 5-core
                        // spike on a 32-thread machine would otherwise be a ripple at the bottom
                        maxValue: 1
                        series: [
                            { name: "峰值", values: page.d.cpuMax || [], color: Theme.series.cpu },
                            { name: "均值", values: page.d.cpuAvg || [], color: Theme.violet }
                        ]
                        label: v => v.toFixed(v >= 10 ? 0 : 1) + " 核"
                        xLabel: (i, n) => page.slotLabel(i)
                        TapHandler { onTapped: page.pickSlot(cpuChart.hoverIndex) }
                    }
                }
            }
            Card {
                Layout.fillWidth: true
                Layout.preferredHeight: memCol.implicitHeight + 32
                ColumnLayout {
                    id: memCol
                    anchors { fill: parent; margins: 16 }
                    spacing: 6
                    RowLayout {
                        Text { text: "内存"; color: Theme.text; font.pixelSize: 15; font.bold: true }
                        Text { text: "已用, 每格取峰值 · 共 " + Ui.HxUtil.formatBytes(page.d.memTotal || 0); color: Theme.textFaint; font.pixelSize: 11; Layout.fillWidth: true }
                    }
                    Legend {
                        items: [{ name: "已用", color: Theme.series.mem, value: page.lastRec >= 0 ? memChart.label(page.d.mem[page.lastRec]) : "" }]
                    }
                    Ui.AreaChart {
                        id: memChart
                        Layout.fillWidth: true
                        legend: false
                        chartHeight: 110
                        capacity: (page.d.mem || []).length
                        maxValue: page.d.memTotal || 1
                        yTickBase: 1024
                        series: [{ name: "已用", values: page.d.mem || [], color: Theme.series.mem }]
                        label: v => Ui.HxUtil.formatBytes(v)
                        xLabel: (i, n) => page.slotLabel(i)
                        TapHandler { onTapped: page.pickSlot(memChart.hoverIndex) }
                    }
                }
            }
            RowLayout {
                Layout.fillWidth: true
                Layout.preferredHeight: 460
                spacing: 14
                Card {
                    Layout.preferredWidth: 300
                    Layout.fillHeight: true
                    ColumnLayout {
                        anchors { fill: parent; margins: 12 }
                        spacing: 6
                        Text { text: "记录的时刻 · " + page.snaps.length; color: Theme.text; font.pixelSize: 14; font.bold: true }
                        Text {
                            visible: page.snaps.length === 0
                            text: "这段时间还没有记录"
                            color: Theme.textFaint
                            font.pixelSize: 12
                        }
                        ListView {
                            id: list
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            clip: true
                            model: page.snaps
                            boundsBehavior: Flickable.StopAtBounds
                            delegate: Rectangle {
                                required property var modelData
                                readonly property bool sel: page.picked.t === modelData.t
                                width: list.width
                                height: 44
                                radius: 8
                                color: sel ? Theme.soft(Theme.pink, 0.16) : rowHover.hovered ? Theme.surfaceHi : "transparent"
                                RowLayout {
                                    anchors { fill: parent; leftMargin: 8; rightMargin: 8 }
                                    spacing: 8
                                    Rectangle { width: 6; height: 6; radius: 3; color: modelData.why === "spike" ? Theme.levelHigh : Theme.textFaint }
                                    ColumnLayout {
                                        spacing: 0
                                        Layout.fillWidth: true
                                        Text { text: page.clock(modelData.t, svc.rangeSecs > 86400) + (modelData.why === "spike" ? "  尖峰" : ""); color: Theme.text; font.pixelSize: 12; font.family: Theme.monoFamily }
                                        Text {
                                            text: modelData.lead ? modelData.lead.name + " " + page.cores(modelData.lead.cpu) : ""
                                            color: Theme.textFaint
                                            font.pixelSize: 11
                                            elide: Text.ElideRight
                                            Layout.fillWidth: true
                                        }
                                    }
                                    Text { text: page.cores(modelData.cpu); color: Theme.levelText(Hx.level("cpuBusy", modelData.cpu / Math.max(modelData.threads, 1))); font.pixelSize: 12; font.family: Theme.monoFamily }
                                }
                                HoverHandler { id: rowHover; cursorShape: Qt.PointingHandCursor }
                                TapHandler { onTapped: page.pickedT = modelData.t }
                            }
                        }
                    }
                }
                SnapshotTable {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    snap: page.picked
                }
            }
        }
    }

    // legend with the newest recorded value and when it was recorded
    component Legend: RowLayout {
        property var items: []
        spacing: 16
        Repeater {
            model: parent.items
            delegate: RowLayout {
                required property var modelData
                spacing: 6
                Rectangle { implicitWidth: 8; implicitHeight: 8; radius: 4; color: modelData.color }
                Text { text: modelData.name; color: Theme.textDim; font.pixelSize: 12 }
                Text { visible: modelData.value !== ""; text: modelData.value; color: Theme.text; font.pixelSize: 12; font.features: { "tnum": 1 } }
            }
        }
        Text {
            text: page.lastRec < 0 ? "这段时间没有记录"
                : "最近记录 " + Qt.formatDateTime(new Date(page.d.times[page.lastRec]), svc.rangeSecs > 86400 ? "MM-dd hh:mm" : "hh:mm")
            color: Theme.textFaint
            font.pixelSize: 11
        }
    }
}
