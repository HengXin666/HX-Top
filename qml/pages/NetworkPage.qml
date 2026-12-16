// 网络: 链路 (which program reaches which host through which proxy, with plain explanations of what is
// wrong on top), 拓扑 (the same seen from the interfaces, live) and 网卡 (the device page).
// Data: NetChainService (`hx-top --json net chains`) while 链路 or 网卡 is shown, NetTopologyService
// (`hx-top --json net topology`) while 拓扑 is shown.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HXTop

Item {
    id: page
    property var entry
    property bool shown
    property string tab: AppInfo.demo("network") || "chains" // HX_TOP_NETWORK_DEMO=topology opens 拓扑
    property bool allWarnings: false
    readonly property var d: svc.data || ({})

    NetChainService { id: svc; active: page.shown && page.tab !== "topology" }

    function rate(bps) {
        if (bps === undefined || bps === null) return "–"
        if (bps >= 1048576) return (bps / 1048576).toFixed(1) + " MB/s"
        return (bps / 1024).toFixed(bps < 10240 ? 1 : 0) + " KB/s"
    }
    function bytes(b) {
        if (b >= 1073741824) return (b / 1073741824).toFixed(1) + " GB"
        if (b >= 1048576) return (b / 1048576).toFixed(1) + " MB"
        return (b / 1024).toFixed(0) + " KB"
    }
    function tint(c, a) { return Qt.rgba(c.r, c.g, c.b, a) }
    function hopColor(kind) {
        switch (kind) {
        case "process": return Theme.pinkInk
        case "local": return Theme.violet
        case "tun": return Theme.sky
        case "iface": return Theme.polka
        case "internet": return Theme.good
        case "lan": return Theme.brown
        case "unknown": return Theme.danger
        default: return Theme.textDim
        }
    }
    function sevColor(s) { return s === "high" ? Theme.danger : s === "medium" ? Theme.warn : Theme.sky }
    // One line under a chain: how it ends, and whether a hop was inferred.
    function chainEnd(c) {
        if (c.status === "loop")
            return "回环: 回到 " + c.loop.returnsTo.label + (c.loop.returnsTo.pid ? " (pid " + c.loop.returnsTo.pid + ")" : "")
                   + ", 环路 " + c.loop.cycle.join(" → ")
        if (c.status === "broken")
            return "断开: 走到 " + c.broken.lastHop.label + " 为止, " + c.broken.detail
        return ""
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 16

        PageHeader {
            Layout.fillWidth: true
            entry: page.entry
            subtitle: page.tab === "topology"
                ? (topo.item && topo.item.nodeCount ? topo.item.nodeCount + " 个节点 · " + topo.item.edgeCount + " 条连线 · "
                   + (topo.item.d.totalSockets || 0) + " 条连接 · 每 1 秒刷新" : "正在读取网卡和连接…")
                : d.totalSockets === undefined ? "正在读取连接…"
                : d.totalSockets + " 条连接 · " + (d.proxies ? d.proxies.length : 0) + " 个中转进程 · 每 2 秒刷新"
        }

        Row {
            spacing: 4
            Repeater {
                model: [{ key: "chains", label: "链路" }, { key: "topology", label: "拓扑" }, { key: "nics", label: "网卡" }]
                delegate: Item {
                    required property var modelData
                    width: tabText.implicitWidth + 24
                    height: 30
                    Text {
                        id: tabText
                        anchors.centerIn: parent
                        text: modelData.label
                        color: page.tab === modelData.key ? Theme.text : Theme.textDim
                        font.pixelSize: 14
                        font.bold: page.tab === modelData.key
                    }
                    Rectangle {
                        anchors.bottom: parent.bottom
                        anchors.horizontalCenter: parent.horizontalCenter
                        width: tabText.implicitWidth
                        height: 3
                        radius: 1.5
                        color: Theme.pink
                        visible: page.tab === modelData.key
                    }
                    MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: page.tab = modelData.key }
                }
            }
        }

        // ---- 链路 ----
        Flickable {
            visible: page.tab === "chains"
            Layout.fillWidth: true
            Layout.fillHeight: true
            contentHeight: chainCol.implicitHeight
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar {}

            ColumnLayout {
                id: chainCol
                width: parent.width - 12
                spacing: 14

                // facts strip
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 12
                    Repeater {
                        model: {
                            const tun = (d.tuns || []).find(t => t.ownerPid)
                            const holder = tun ? (d.proxies || []).find(p => p.pid === tun.ownerPid) : null
                            const over = (d.warnings || []).filter(w => w.kind === "proxy_over_proxy" && w.severity === "high").length
                            const chains = d.chains || []
                            const loops = chains.filter(c => c.status === "loop").length
                            const broken = chains.filter(c => c.status === "broken").length
                            return [
                                { k: "连接", v: d.totalSockets === undefined ? "–" : String(d.totalSockets), sub: (d.unresolvedSockets || 0) + " 条属主无权读取", c: Theme.pinkInk },
                                { k: "TUN", v: tun ? tun.name : "无", sub: tun ? "由 " + (holder ? holder.name : "pid " + tun.ownerPid) + " 持有 (" + (tun.ownerVia === "fd" ? "读到 fd" : "控制接口报告") + ")" : "没有被进程持有的 TUN", c: Theme.sky },
                                { k: "代理套代理", v: String(over), sub: over ? "处两层代理叠加" : "没有", c: over ? Theme.danger : Theme.good },
                                { k: "链路", v: String(chains.length), sub: loops || broken ? loops + " 条回环 · " + broken + " 条断开" : "都从进程走到了尽头", c: loops ? Theme.danger : broken ? Theme.warn : Theme.good }
                            ]
                        }
                        delegate: Card {
                            required property var modelData
                            Layout.fillWidth: true
                            implicitHeight: 92
                            Column {
                                anchors.fill: parent
                                anchors.margins: 14
                                spacing: 4
                                Text { text: modelData.k; color: Theme.textFaint; font.pixelSize: 12 }
                                Text { text: modelData.v; color: modelData.c; font.pixelSize: 22; font.bold: true }
                                Text { text: modelData.sub; color: Theme.textDim; font.pixelSize: 11; elide: Text.ElideRight; width: parent.width }
                            }
                        }
                    }
                }

                // warnings, most serious first
                Text { text: "需要注意"; color: Theme.text; font.pixelSize: 16; font.bold: true; visible: (d.warnings || []).length > 0 }
                Repeater {
                    model: (d.warnings || []).slice(0, page.allWarnings ? 100 : 3)
                    delegate: Card {
                        required property var modelData
                        Layout.fillWidth: true
                        implicitHeight: wcol.implicitHeight + 24
                        Rectangle { width: 4; radius: 2; anchors.left: parent.left; anchors.top: parent.top; anchors.bottom: parent.bottom; anchors.margins: 10; color: page.sevColor(modelData.severity) }
                        Column {
                            id: wcol
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.top: parent.top
                            anchors.leftMargin: 26
                            anchors.rightMargin: 16
                            anchors.topMargin: 12
                            spacing: 6
                            Text { width: parent.width; text: modelData.title; color: Theme.text; font.pixelSize: 14; font.bold: true; wrapMode: Text.Wrap }
                            Text { width: parent.width; text: modelData.detail; color: Theme.textDim; font.pixelSize: 12; wrapMode: Text.Wrap; lineHeight: 1.25 }
                        }
                    }
                }

                Text {
                    visible: (d.warnings || []).length > 3
                    text: page.allWarnings ? "收起" : "另有 " + ((d.warnings || []).length - 3) + " 条提醒, 展开"
                    color: Theme.pinkInk
                    font.pixelSize: 12
                    MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: page.allWarnings = !page.allWarnings }
                }

                // per program
                Text { text: "按程序"; color: Theme.text; font.pixelSize: 16; font.bold: true; Layout.topMargin: 6 }
                Repeater {
                    model: (d.groups || []).slice(0, 30)
                    delegate: Card {
                        id: gcard
                        required property var modelData
                        Layout.fillWidth: true
                        implicitHeight: gcol.implicitHeight + 24
                        Column {
                            id: gcol
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.top: parent.top
                            anchors.margins: 14
                            spacing: 8
                            RowLayout {
                                width: parent.width
                                spacing: 14
                                Text { text: gcard.modelData.name; color: Theme.text; font.pixelSize: 14; font.bold: true }
                                Text { text: gcard.modelData.pids.length ? "pid " + gcard.modelData.pids.slice(0, 3).join(", ") : ""; color: Theme.textFaint; font.pixelSize: 11; font.family: Theme.monoFamily }
                                Item { Layout.fillWidth: true }
                                Repeater {
                                    model: [
                                        gcard.modelData.conns + " 连接",
                                        page.rate(gcard.modelData.rateBps),
                                        gcard.modelData.avgRttMs === null ? "RTT –" : "RTT " + gcard.modelData.avgRttMs.toFixed(0) + " ms",
                                        "重传 " + gcard.modelData.retrans,
                                        gcard.modelData.closeWait ? "CLOSE_WAIT " + gcard.modelData.closeWait : ""
                                    ]
                                    delegate: Text {
                                        required property var modelData
                                        required property int index
                                        visible: modelData !== ""
                                        text: modelData
                                        color: index === 0 && gcard.modelData.conns >= 200 ? Theme.danger
                                             : index === 3 && gcard.modelData.retrans >= 200 ? Theme.warn
                                             : index === 4 ? Theme.warn : Theme.textDim
                                        font.pixelSize: 12
                                        font.family: Theme.monoFamily
                                    }
                                }
                            }
                            Repeater {
                                model: gcard.modelData.chains.slice(0, 4)
                                delegate: Flow {
                                    id: flow
                                    required property var modelData
                                    width: parent.width
                                    spacing: 6
                                    Repeater {
                                        model: flow.modelData.hops
                                        delegate: Row {
                                            required property var modelData
                                            required property int index
                                            spacing: 6
                                            Text { visible: index > 0; text: "→"; color: Theme.textFaint; font.pixelSize: 12; anchors.verticalCenter: parent.verticalCenter }
                                            Rectangle {
                                                height: 22
                                                width: Math.min(pillText.implicitWidth + 16, 340)
                                                radius: 11
                                                // the hop a loop returns to, and the repeat at its end, share the warn ring
                                                readonly property bool cycleEnd: flow.modelData.status === "loop"
                                                    && (index === flow.modelData.loop.returnsToIndex || index === flow.modelData.hops.length - 1)
                                                color: page.tint(page.hopColor(modelData.kind), Theme.dark ? 0.16 : 0.10)
                                                border.color: cycleEnd ? Theme.danger
                                                    : page.tint(page.hopColor(modelData.kind), modelData.inferred ? 0.25 : 0.55)
                                                border.width: cycleEnd ? 2 : 1
                                                Text {
                                                    id: pillText
                                                    anchors.centerIn: parent
                                                    width: Math.min(implicitWidth, 324)
                                                    text: (modelData.inferred ? "≈ " : "") + modelData.label
                                                    elide: Text.ElideMiddle
                                                    color: page.hopColor(modelData.kind)
                                                    font.pixelSize: 11
                                                }
                                            }
                                        }
                                    }
                                    Text {
                                        text: "× " + flow.modelData.conns + (flow.modelData.inferred ? "  ·  含推断" : "")
                                              + (flow.modelData.rule ? "  ·  " + flow.modelData.rule : "")
                                        color: Theme.textFaint
                                        font.pixelSize: 11
                                        font.family: Theme.monoFamily
                                        height: 22
                                        verticalAlignment: Text.AlignVCenter
                                    }
                                    Text {
                                        visible: flow.modelData.status !== "ok"
                                        width: parent.width
                                        text: page.chainEnd(flow.modelData)
                                        color: flow.modelData.status === "loop" ? Theme.danger : Theme.warn
                                        font.pixelSize: 12
                                        wrapMode: Text.Wrap
                                    }
                                }
                            }
                            Text {
                                visible: gcard.modelData.chains.length > 4
                                text: "另有 " + (gcard.modelData.chains.length - 4) + " 条不同链路"
                                color: Theme.textFaint
                                font.pixelSize: 11
                            }
                        }
                    }
                }

                // per host
                Text { text: "按目标"; color: Theme.text; font.pixelSize: 16; font.bold: true; Layout.topMargin: 6 }
                Card {
                    Layout.fillWidth: true
                    implicitHeight: hostCol.implicitHeight + 16
                    Column {
                        id: hostCol
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.top: parent.top
                        anchors.margins: 8
                        Repeater {
                            model: (d.hosts || []).slice(0, 25)
                            delegate: Rectangle {
                                required property var modelData
                                required property int index
                                width: hostCol.width
                                height: 30
                                radius: Theme.radiusSm
                                color: index % 2 ? "transparent" : Theme.surfaceHi
                                RowLayout {
                                    anchors.fill: parent
                                    anchors.leftMargin: 10
                                    anchors.rightMargin: 10
                                    spacing: 12
                                    Text { Layout.preferredWidth: 260; text: modelData.host; color: Theme.brown; font.pixelSize: 12; elide: Text.ElideMiddle }
                                    Text { Layout.preferredWidth: 60; text: modelData.conns + " 条"; color: modelData.conns >= 100 ? Theme.danger : Theme.text; font.pixelSize: 12; font.family: Theme.monoFamily }
                                    Text { Layout.fillWidth: true; text: modelData.via; color: Theme.polka; font.pixelSize: 12; elide: Text.ElideRight }
                                    Text { Layout.preferredWidth: 90; text: "重传 " + modelData.retrans; color: modelData.retrans >= 200 ? Theme.warn : Theme.textDim; font.pixelSize: 12; font.family: Theme.monoFamily }
                                    Text { Layout.preferredWidth: 70; text: modelData.rttMs === null ? "–" : modelData.rttMs.toFixed(0) + " ms"; color: Theme.textDim; font.pixelSize: 12; font.family: Theme.monoFamily }
                                    Text { Layout.preferredWidth: 150; text: modelData.procs.join(", "); color: Theme.textFaint; font.pixelSize: 12; elide: Text.ElideRight }
                                }
                            }
                        }
                    }
                }
                Item { implicitHeight: 8 }
            }
        }

        // ---- 拓扑 ----
        Loader {
            id: topo
            Layout.fillWidth: true
            Layout.fillHeight: true
            active: page.tab === "topology"
            visible: active
            sourceComponent: TopologyView { live: page.shown && page.tab === "topology" }
        }

        // ---- 网卡 ---- the device page's interfaces, charts and facts, without its own header
        Loader {
            Layout.fillWidth: true
            Layout.fillHeight: true
            active: page.tab === "nics"
            visible: active
            sourceComponent: DevicePage { entry: page.entry; shown: page.shown && page.tab === "nics"; showHeader: false }
        }
    }
}
