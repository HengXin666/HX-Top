// 总览: the mascot with what needs doing, live numbers, the problem list and who uses the most memory.
// Everything leads somewhere: a problem opens its detail sheet, a number its device page, a top user 来源
import QtQuick
import QtQuick.Layouts
import HXTop

Item {
    id: page
    property var entry
    property bool shown
    readonly property var dev: Hx.dev
    readonly property var sum: Hx.summary
    readonly property var cpu: dev.cpu || ({})
    readonly property var mem: dev.mem || ({})
    readonly property var home: dev.home || ({})
    signal navigate(string id)

    function uptimeText(s) {
        const d = Math.floor(s / 86400), h = Math.floor(s % 86400 / 3600), m = Math.floor(s % 3600 / 60)
        return d > 0 ? d + " 天 " + h + " 时" : h + " 时 " + m + " 分"
    }
    readonly property string headline: {
        if (!Hx.hasAnalysis) return "正在看一眼…"
        const n = sum.problemCount
        const tail = home.full ? ", /home 快满了" : ""
        return n === 0 ? "都挺好, 没有要处理的" + tail : "有 <font color=\"" + Theme.pinkInk + "\">" + n + "</font> 项值得看一眼" + tail
    }
    readonly property string detail: {
        if (!Hx.hasAnalysis) return ""
        let s = sum.endableCount > 0 ? "其中 " + sum.endableCount + " 项可以直接关, 能腾出 " + Theme.bytes(sum.endableBytes)
                                     : sum.procCount + " 个进程里没有闲着占内存, 重复运行或一直很忙的"
        if (home.avail !== undefined) s += "; /home 只剩 " + Theme.bytes(home.avail)
        if (Hx.moodWhy) s += "; " + Hx.moodWhy
        return s
    }

    Flickable {
        anchors.fill: parent
        contentHeight: col.implicitHeight
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        ColumnLayout {
            id: col
            width: parent.width
            spacing: 18

            PageHeader {
                entry: page.entry
                subtitle: AppInfo.host + "  ·  " + (page.cpu.name || "") + "  ·  已开机 " + page.uptimeText(Hx.uptime)
            }

            // hero: mood, what is going on, what to do
            Card {
                Layout.fillWidth: true
                Layout.preferredHeight: 150
                RowLayout {
                    anchors { fill: parent; leftMargin: 18; rightMargin: 22 }
                    spacing: 18
                    Mascot { mood: Hx.mood; Layout.preferredWidth: 120; Layout.preferredHeight: 140; Layout.alignment: Qt.AlignBottom }
                    Rectangle {
                        Layout.fillWidth: true
                        Layout.preferredHeight: 102
                        radius: Theme.radius
                        color: Theme.surfaceHi
                        border.color: Theme.line
                        ColumnLayout {
                            anchors { fill: parent; margins: 16 }
                            spacing: 6
                            Text { text: "いまのようす · 现在"; color: Theme.textFaint; font.pixelSize: 11 }
                            Text { text: page.headline; textFormat: Text.StyledText; color: Theme.text; font.pixelSize: 20; font.bold: true; elide: Text.ElideRight; Layout.fillWidth: true }
                            Text { text: page.detail; color: Theme.textDim; font.pixelSize: 12; elide: Text.ElideRight; Layout.fillWidth: true }
                        }
                    }
                    ColumnLayout {
                        spacing: 10
                        HxButton {
                            kind: "primary"
                            Layout.preferredWidth: 150
                            visible: (page.sum.endableCount || 0) > 0
                            text: "结束可以关的 " + page.sum.endableCount + " 项"
                            onClicked: Dialogs.confirmEnd(page.sum.endablePids, "结束可以关的 " + page.sum.endableCount + " 项?")
                        }
                        HxButton { Layout.preferredWidth: 150; text: "查看问题清单"; onClicked: Dialogs.go("problems") }
                    }
                }
            }

            SectionHead { title: "现在"; note: "每秒采样 · 窗口在后台时降频, 最小化时停"; Layout.fillWidth: true }

            RowLayout {
                Layout.fillWidth: true
                spacing: 14
                Card {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 280
                    // the chart opens 处理器
                    TapHandler { onTapped: Dialogs.go("cpu") }
                    HoverHandler { cursorShape: Qt.PointingHandCursor }
                    ColumnLayout {
                        anchors { fill: parent; margins: 16 }
                        spacing: 6
                        RowLayout {
                            spacing: 10
                            Text { text: (page.cpu.cores || 0).toFixed(1) + " 核"; color: Theme.text; font.pixelSize: 26; font.bold: true; font.family: Theme.monoFamily }
                            Item { Layout.fillWidth: true }
                            Legend { label: "处理器"; series: "cpu" }
                            Legend { label: "显卡"; series: "gpu" }
                        }
                        Text {
                            Layout.fillWidth: true
                            textFormat: Text.StyledText
                            text: "处理器在忙的核 · 共 " + (page.cpu.count || 0) + " 线程 · 峰值 <font color=\"" + Theme.pinkInk + "\">" + (Hx.peak("cpu") / 100 * (page.cpu.count || 0)).toFixed(1) + " 核</font>"
                            color: Theme.textDim
                            font.pixelSize: 12
                            wrapMode: Text.Wrap
                            maximumLineCount: 2
                        }
                        Chart { Layout.fillWidth: true; Layout.fillHeight: true; lines: [{ key: "gpu", series: "gpu", main: false }, { key: "cpu", series: "cpu", main: true }] }
                        RowLayout {
                            Text { text: "84 秒前"; color: Theme.textFaint; font.pixelSize: 10 }
                            Item { Layout.fillWidth: true }
                            Text { text: "每秒一个点 · 纵轴 0–100%"; color: Theme.textFaint; font.pixelSize: 10 }
                            Item { Layout.fillWidth: true }
                            Text { text: "现在"; color: Theme.textFaint; font.pixelSize: 10 }
                        }
                    }
                }
                Card {
                    Layout.preferredWidth: 420
                    Layout.preferredHeight: 280
                    GridLayout {
                        anchors.fill: parent
                        columns: 2
                        rowSpacing: 0
                        columnSpacing: 0
                        readonly property var gpu: (page.dev.gpus || []).length ? page.dev.gpus[page.dev.gpus.length - 1] : null
                        StatTile {
                            Layout.fillWidth: true; Layout.fillHeight: true
                            target: "memory"; label: "内存"; value: Theme.bytes(page.mem.used || 0).split(" ")[0]
                            unit: " " + Theme.bytes(page.mem.used || 0).split(" ")[1] + " / " + Theme.bytes(page.mem.total || 0)
                            sub: "可用 " + Theme.bytes(page.mem.avail || 0)
                        }
                        StatTile {
                            Layout.fillWidth: true; Layout.fillHeight: true
                            target: "memory"; label: "交换"; value: Theme.bytes(page.mem.swapUsed || 0).split(" ")[0]
                            unit: " " + Theme.bytes(page.mem.swapUsed || 0).split(" ")[1] + " / " + Theme.bytes(page.mem.swapTotal || 0)
                            sub: "剩 " + Theme.bytes(page.mem.swapFree || 0) + ((page.mem.swapOut || 0) > 20e6 ? ", 换出偏多" : "")
                            tone: (page.mem.swapOut || 0) > 20e6 ? "danger" : ""
                        }
                        StatTile {
                            Layout.fillWidth: true; Layout.fillHeight: true
                            readonly property var g: parent.gpu
                            target: "gpu"; label: "显存"
                            value: g && g.vramUsed !== undefined ? Theme.bytes(g.vramUsed).split(" ")[0] : (g && g.asleep ? "休眠" : "—")
                            unit: g && g.vramUsed !== undefined ? " " + Theme.bytes(g.vramUsed).split(" ")[1] + " / " + Theme.bytes(g.vramTotal) : ""
                            sub: !g ? "没有找到显卡" : [g.power !== undefined ? g.power.toFixed(0) + " W" : "", g.temp !== undefined ? g.temp.toFixed(0) + "°C" : "", g.usage !== undefined ? "忙 " + Math.round(g.usage * 100) + "%" : ""].filter(x => x).join(" · ")
                        }
                        StatTile {
                            Layout.fillWidth: true; Layout.fillHeight: true
                            target: "storage"; label: "/home 剩"; value: Theme.bytes(page.home.avail || 0).split(" ")[0]
                            unit: " " + (Theme.bytes(page.home.avail || 0).split(" ")[1] || "")
                            sub: "剩余 · 共 " + Theme.bytes(page.home.total || 0)
                            tone: (page.home.avail || 0) < 10 * 1073741824 ? "danger" : ""
                        }
                        StatTile {
                            Layout.fillWidth: true; Layout.fillHeight: true
                            target: "cpu"; label: "处理器温度"; value: page.cpu.temp !== undefined ? page.cpu.temp.toFixed(0) : "—"; unit: "°C"
                            sub: (page.cpu.count || 0) + " 线程 · 负载 " + (page.cpu.load1 || 0).toFixed(2)
                        }
                        StatTile {
                            Layout.fillWidth: true; Layout.fillHeight: true
                            readonly property real rx: Hx.series("rx").length ? Hx.series("rx")[Hx.series("rx").length - 1] : 0
                            readonly property real tx: Hx.series("tx").length ? Hx.series("tx")[Hx.series("tx").length - 1] : 0
                            target: "network"; label: "网络"; value: Theme.rate(rx).split(" ")[0]; unit: " " + Theme.rate(rx).split(" ")[1]
                            sub: "下行 · 上行 " + Theme.rate(tx)
                        }
                    }
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 14
                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.preferredWidth: 1
                    Layout.alignment: Qt.AlignTop
                    spacing: 8
                    RowLayout {
                        Layout.fillWidth: true
                        SectionHead { title: "需要处理"; count: Hx.hasAnalysis ? String(page.sum.problemCount) : ""; note: "点一行看为什么"; Layout.fillWidth: true }
                        Text { text: "全部 →"; color: Theme.pinkInk; font.pixelSize: 12; font.bold: true; TapHandler { onTapped: Dialogs.go("problems") } HoverHandler { cursorShape: Qt.PointingHandCursor } }
                    }
                    Repeater {
                        model: Hx.problemRows
                        delegate: ProblemRow { required property var row; required property int index; visible: index < 5; problem: row; Layout.fillWidth: true; compact: true }
                    }
                    Text { visible: Hx.hasAnalysis && page.sum.problemCount === 0; text: "没有要处理的, 一切正常"; color: Theme.textFaint; font.pixelSize: 13 }
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.preferredWidth: 1
                    Layout.alignment: Qt.AlignTop
                    spacing: 4
                    SectionHead { title: "占用最多"; note: "按来源合计内存加交换 · 点开看来源"; Layout.fillWidth: true }
                    Repeater {
                        model: (page.sum.topGroups || []).slice(0, 6)
                        delegate: BarRow {
                            required property var modelData
                            required property int index
                            Layout.fillWidth: true
                            TapHandler { onTapped: Dialogs.go("origins") }
                            HoverHandler { cursorShape: Qt.PointingHandCursor }
                            showIcon: true
                            hints: [modelData.label]
                            name: modelData.label
                            sub: modelData.kind
                            value: Theme.bytes(modelData.bytes)
                            frac: modelData.frac
                            tint: [Theme.pink, Theme.violet, Theme.sky, Theme.polka, Theme.brown, Theme.cream][index % 6]
                        }
                    }
                }
            }
            Item { height: 8 }
        }
    }

    component Legend: Row {
        property string label
        property string series
        spacing: 5
        Rectangle { width: 8; height: 8; radius: 2; color: Theme.series[parent.series]; anchors.verticalCenter: parent.verticalCenter }
        Text { text: parent.label; color: Theme.textDim; font.pixelSize: 11 }
    }
}
