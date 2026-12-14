// 网络 → 拓扑: the machine seen from its network interfaces, as a node graph. Programs on the left, then local
// proxy cores, the TUN and the core that owns it, the interfaces, the gateway and the internet. Every wire says
// whether the link is up and carries moving dots and its rate while bytes flow. Drag the background to pan,
// wheel to zoom, drag a node to move it, click a node to pick out its wires (click again to show all).
// Data: NetTopologyService (`hx-top --json net topology`), every second, only while this tab is shown.
import QtQuick
import QtQuick.Layouts
import HXTop

Item {
    id: view
    property bool live: false
    readonly property var d: svc.data || ({})
    readonly property int nodeCount: (d.nodes || []).length
    readonly property int edgeCount: (d.edges || []).length

    property real zoom: 1
    property real panX: 0
    property real panY: 0
    property var moved: ({}) // node id -> {x, y} the user dragged it to
    property var geo: ({})   // node id -> {x, y, w, h}
    property bool touched: false // the user panned, zoomed or moved a node: stop fitting on resize
    property string pickedId: ""
    property string hoverId: ""
    property var adjacent: ({}) // node id -> true, for the picked node's neighbours
    // HX_TOP_TOPOLOGY_DEMO=<node label> picks that node and shows its card (headless screenshots)
    readonly property string demoPick: AppInfo.demo("topology")

    readonly property int nodeW: 188
    readonly property int colGap: 100
    readonly property int rowGap: 18
    readonly property int pinStep: 14

    NetTopologyService { id: svc; active: view.live }

    ListModel { id: nodeModel }
    ListModel { id: edgeModel }

    onDChanged: sync()

    function nodeHeight(n, pins) {
        const base = 86 + (n.ports && n.ports.length ? 16 : 0)
        return Math.max(base, 30 + pins * pinStep)
    }

    // Data -> positions (layer/order from the model, sizes from content, the user's drags on top) -> models.
    function sync() {
        const nodes = d.nodes || [], edges = d.edges || []
        const ins = {}, outs = {}
        for (const e of edges) {
            ins[e.to] = (ins[e.to] || 0) + 1
            outs[e.from] = (outs[e.from] || 0) + 1
        }
        const cols = {}
        for (const n of nodes) (cols[n.layer] = cols[n.layer] || []).push(n)
        let tallest = 0
        const colH = {}
        for (const c in cols) {
            cols[c].sort((a, b) => a.order - b.order)
            let h = 0
            for (const n of cols[c]) h += nodeHeight(n, Math.max(ins[n.id] || 0, outs[n.id] || 0)) + rowGap
            colH[c] = h - rowGap
            tallest = Math.max(tallest, colH[c])
        }
        const g = {}
        for (const c in cols) {
            let y = (tallest - colH[c]) / 2
            for (const n of cols[c]) {
                const h = nodeHeight(n, Math.max(ins[n.id] || 0, outs[n.id] || 0))
                const m = moved[n.id]
                g[n.id] = { x: m ? m.x : c * (nodeW + colGap), y: m ? m.y : y, w: nodeW, h: h }
                y += h + rowGap
            }
        }
        geo = g
        syncNodes(nodes)
        syncEdges(edges)
        if (!touched)
            fit()
        if (demoPick !== "" && pickedId === "")
            for (const n of nodes) if (n.label === demoPick) { pickedId = n.id; hoverId = n.id; break }
        updatePick()
    }

    // Keyed, in-place model updates: only roles whose value changed are written, so delegates (and the
    // running dot animations) survive every refresh and unchanged bindings stay quiet.
    property var nodeCache: ({}) // id -> last written values
    property var edgeCache: ({})
    function upsert(model, cache, keyRole, items) {
        let removed = false
        for (let i = model.count - 1; i >= 0; --i) {
            const k = model.get(i)[keyRole]
            if (!items[k]) { model.remove(i); delete cache[k]; removed = true }
        }
        if (removed || !cache.__rows) {
            cache.__rows = {}
            for (let i = 0; i < model.count; ++i) cache.__rows[model.get(i)[keyRole]] = i
        }
        for (const k in items) {
            const v = items[k], old = cache[k]
            if (old === undefined) {
                cache.__rows[k] = model.count
                model.append(v)
            } else {
                const row = cache.__rows[k]
                for (const r in v) if (old[r] !== v[r]) model.setProperty(row, r, v[r])
            }
            cache[k] = v
        }
    }

    function syncNodes(nodes) {
        const items = {}
        for (const n of nodes) {
            const p = geo[n.id]
            items[n.id] = {
                nid: n.id, kind: n.kind, label: n.label, sub: n.sub, up: n.up, warn: n.warn,
                rx: n.rxBps === null ? -1 : n.rxBps, tx: n.txBps === null ? -1 : n.txBps,
                rate: n.rateBps === null ? -1 : n.rateBps, conns: n.conns,
                ports: (n.ports || []).map(x => ":" + x).join(" "),
                nx: p.x, ny: p.y, nw: p.w, nh: p.h
            }
        }
        upsert(nodeModel, nodeCache, "nid", items)
    }

    // Pins: a node's wires leave and enter in the order of the node at their other end, top to bottom.
    function edgeGeometry(edges) {
        const inList = {}, outList = {}
        for (const e of edges) {
            (inList[e.to] = inList[e.to] || []).push(e);
            (outList[e.from] = outList[e.from] || []).push(e)
        }
        const cy = id => geo[id] ? geo[id].y + geo[id].h / 2 : 0
        const pinY = (id, i, count) => {
            const p = geo[id]
            return p.y + (p.h - (count - 1) * pinStep) / 2 + i * pinStep + 4
        }
        const pos = {}
        for (const id in inList) {
            const l = inList[id].sort((a, b) => cy(a.from) - cy(b.from))
            l.forEach((e, i) => { (pos[e.from + ">" + e.to + ">" + e.kind] = pos[e.from + ">" + e.to + ">" + e.kind] || {}).y2 = pinY(id, i, l.length) })
        }
        for (const id in outList) {
            const l = outList[id].sort((a, b) => cy(a.to) - cy(b.to))
            l.forEach((e, i) => { (pos[e.from + ">" + e.to + ">" + e.kind] = pos[e.from + ">" + e.to + ">" + e.kind] || {}).y1 = pinY(id, i, l.length) })
        }
        return pos
    }

    function syncEdges(edges) {
        const live = edges.filter(e => geo[e.from] && geo[e.to])
        const pos = edgeGeometry(live)
        const items = {}
        for (const e of live) {
            const key = e.from + ">" + e.to + ">" + e.kind, a = geo[e.from], b = geo[e.to], p = pos[key]
            items[key] = {
                eid: key, from: e.from, to: e.to, kind: e.kind, up: e.up, bps: e.bps === null ? -1 : e.bps,
                conns: e.conns, loop: e.loop, linkState: e.state,
                x1: a.x + a.w, y1: p.y1, x2: b.x, y2: p.y2
            }
        }
        upsert(edgeModel, edgeCache, "eid", items)
    }

    function moveNode(id, x, y) {
        const m = Object.assign({}, moved)
        m[id] = { x: x, y: y }
        moved = m
        touched = true
        const g = Object.assign({}, geo)
        g[id] = Object.assign({}, g[id], { x: x, y: y })
        geo = g
        syncNodes(d.nodes || [])
        syncEdges(d.edges || [])
    }

    function relayout() {
        moved = ({})
        touched = false
        sync()
    }

    function fit() {
        let x0 = 1e9, y0 = 1e9, x1 = -1e9, y1 = -1e9
        for (const id in geo) {
            const p = geo[id]
            x0 = Math.min(x0, p.x); y0 = Math.min(y0, p.y)
            x1 = Math.max(x1, p.x + p.w); y1 = Math.max(y1, p.y + p.h)
        }
        if (x1 < x0) return
        const pad = 40
        zoom = Math.max(0.3, Math.min(1.25, Math.min((stage.width - 2 * pad) / (x1 - x0), (stage.height - 2 * pad) / (y1 - y0))))
        panX = (stage.width - (x1 - x0) * zoom) / 2 - x0 * zoom
        panY = (stage.height - (y1 - y0) * zoom) / 2 - y0 * zoom
        touched = false
    }

    function zoomAt(px, py, factor) {
        const z = Math.max(0.25, Math.min(2.5, zoom * factor))
        panX = px - (px - panX) * z / zoom
        panY = py - (py - panY) * z / zoom
        zoom = z
        touched = true
    }

    function updatePick() {
        const a = {}
        if (pickedId !== "") {
            a[pickedId] = true
            for (const e of d.edges || []) {
                if (e.from === pickedId) a[e.to] = true
                if (e.to === pickedId) a[e.from] = true
            }
        }
        adjacent = a
    }
    onPickedIdChanged: updatePick()

    function rateText(v) {
        if (v === undefined || v === null || v < 0) return "–"
        if (v >= 1048576) return (v / 1048576).toFixed(1) + " MB/s"
        if (v >= 1024) return (v / 1024).toFixed(v >= 10240 ? 0 : 1) + " KB/s"
        return Math.round(v) + " B/s"
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 10

        // proxy over proxy / loops, in words
        Rectangle {
            Layout.fillWidth: true
            visible: (d.warnings || []).length > 0
            implicitHeight: 34
            radius: Theme.radiusSm
            color: Qt.alpha(Theme.warn, Theme.dark ? 0.12 : 0.10)
            border.color: Qt.alpha(Theme.warn, 0.5)
            Rectangle { x: 8; y: 8; width: 4; height: parent.height - 16; radius: 2; color: Theme.warn }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                x: 22
                width: parent.width - 34
                elide: Text.ElideRight
                text: (d.warnings || []).length ? d.warnings[0].title + ((d.warnings.length > 1) ? "   (共 " + d.warnings.length + " 条, 警告色的线就是它们)" : "   (警告色的线)") : ""
                color: Theme.text
                font.pixelSize: 12
            }
        }

        // legend and controls
        RowLayout {
            Layout.fillWidth: true
            spacing: 14
            Flow {
                Layout.fillWidth: true
                Layout.preferredWidth: 100
                Layout.alignment: Qt.AlignVCenter
                spacing: 14
                Repeater {
                model: [
                    { c: Theme.violet, t: "代理端口" }, { c: Theme.sky, t: "TUN 接管" }, { c: Theme.good, t: "直连" },
                    { c: Theme.polka, t: "本机服务" }, { c: Theme.pinkInk, t: "出口" }, { c: Theme.brown, t: "转发" },
                    { c: Theme.warn, t: "代理套代理 / 回环" }, { c: Theme.textFaint, t: "断开", dash: true }
                ]
                delegate: Row {
                    id: key
                    required property var modelData
                    spacing: 6
                    Row {
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 2
                        Repeater {
                            model: key.modelData.dash ? 4 : 1
                            delegate: Rectangle { width: key.modelData.dash ? 3 : 18; height: 3; radius: 1.5; color: key.modelData.c }
                        }
                    }
                    Text { text: modelData.t; color: Theme.textDim; font.pixelSize: 11 }
                }
                }
            }
            Text {
                text: Math.round(view.zoom * 100) + "%"
                color: Theme.textFaint
                font.pixelSize: 11
                font.family: Theme.monoFamily
            }
            HxButton { text: "−"; implicitWidth: 30; implicitHeight: 28; onClicked: view.zoomAt(stage.width / 2, stage.height / 2, 1 / 1.2) }
            HxButton { text: "+"; implicitWidth: 30; implicitHeight: 28; onClicked: view.zoomAt(stage.width / 2, stage.height / 2, 1.2) }
            HxButton { visible: view.pickedId !== ""; text: "显示全部"; implicitHeight: 28; onClicked: view.pickedId = "" }
            HxButton { text: "适应窗口"; implicitHeight: 28; onClicked: view.fit() }
            HxButton { text: "重新布局"; implicitHeight: 28; onClicked: view.relayout() }
        }

        Card {
            id: stage
            Layout.fillWidth: true
            Layout.fillHeight: true
            color: Theme.sheet
            onWidthChanged: if (!view.touched) view.fit()
            onHeightChanged: if (!view.touched) view.fit()

            // background: pan, zoom, clear the pick
            DragHandler {
                id: pan
                target: null
                property point start
                property point origin
                onActiveChanged: if (active) { start = centroid.scenePosition; origin = Qt.point(view.panX, view.panY) }
                onCentroidChanged: if (active) {
                    view.touched = true
                    view.panX = origin.x + centroid.scenePosition.x - start.x
                    view.panY = origin.y + centroid.scenePosition.y - start.y
                }
            }
            WheelHandler {
                acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                onWheel: (ev) => view.zoomAt(point.position.x, point.position.y, Math.pow(1.0015, ev.angleDelta.y))
            }

            Item {
                id: canvas
                x: view.panX
                y: view.panY
                scale: view.zoom
                transformOrigin: Item.TopLeft

                Repeater {
                    model: edgeModel
                    delegate: TopoWire {
                        live: view.live
                        dim: view.pickedId === "" || from === view.pickedId || to === view.pickedId ? 1 : 0.15
                    }
                }
                Repeater {
                    model: nodeModel
                    delegate: TopoNode {
                        picked: view.pickedId === nid
                        dim: view.pickedId === "" || view.adjacent[nid] ? 1 : 0.35
                        onMoved: (id, x, y) => view.moveNode(id, x, y)
                        onTapped: (id) => view.pickedId = view.pickedId === id ? "" : id
                        onHovered: (id, on) => view.hoverId = on ? id : (view.hoverId === id ? "" : view.hoverId)
                    }
                }
            }

            // hover card, outside the zoomed canvas so it reads at 100 %
            Rectangle {
                id: tip
                readonly property var node: {
                    if (view.hoverId === "") return null
                    for (const n of view.d.nodes || []) if (n.id === view.hoverId) return n
                    return null
                }
                readonly property var g: node ? view.geo[node.id] : null
                readonly property var wires: {
                    if (!node) return []
                    const out = []
                    const name = id => { for (const n of view.d.nodes || []) if (n.id === id) return n.label; return id }
                    for (const e of view.d.edges || []) {
                        if (e.from !== node.id && e.to !== node.id) continue
                        const other = e.from === node.id ? "→ " + name(e.to) : "← " + name(e.from)
                        out.push(other + "   " + (!e.up ? (e.state || "断开") : (e.bps !== null && e.bps >= 1 ? view.rateText(e.bps) : "空闲"))
                                 + (e.conns ? " · " + e.conns + " 连接" : "") + (e.loop ? " · 代理套代理" : ""))
                    }
                    return out.slice(0, 8)
                }
                visible: node !== null && g !== null && !pan.active
                x: g ? Math.min(stage.width - width - 8, Math.max(8, view.panX + (g.x + g.w) * view.zoom + 10)) : 0
                y: g ? Math.min(stage.height - height - 8, Math.max(8, view.panY + g.y * view.zoom)) : 0
                width: 300
                height: tipCol.implicitHeight + 20
                radius: Theme.radiusSm
                color: Theme.surface
                border.color: Theme.line
                Column {
                    id: tipCol
                    x: 12
                    y: 10
                    width: parent.width - 24
                    spacing: 4
                    Text { width: parent.width; text: tip.node ? tip.node.label : ""; color: Theme.text; font.pixelSize: 13; font.bold: true; elide: Text.ElideRight }
                    Repeater {
                        model: tip.node ? tip.node.detail : []
                        delegate: Text { required property var modelData; width: tipCol.width; text: modelData; color: Theme.textDim; font.pixelSize: 11; wrapMode: Text.Wrap }
                    }
                    Rectangle { width: parent.width; height: 1; color: Theme.line; visible: tip.wires.length > 0 }
                    Repeater {
                        model: tip.wires
                        delegate: Text { required property var modelData; width: tipCol.width; text: modelData; color: Theme.text; font.pixelSize: 11; font.family: Theme.monoFamily; elide: Text.ElideRight }
                    }
                }
            }

            Text {
                anchors.centerIn: parent
                visible: view.nodeCount === 0
                text: svc.error !== "" ? "读不到网络状态: " + svc.error : "正在读取网卡和连接…"
                color: Theme.textDim
                font.pixelSize: 13
            }
            Text {
                anchors.left: parent.left
                anchors.bottom: parent.bottom
                anchors.margins: 10
                visible: view.nodeCount > 0
                text: "拖动背景平移 · 滚轮缩放 · 拖动节点 · 点节点只看它的连线, 再点一次恢复"
                color: Theme.textFaint
                font.pixelSize: 10
            }
        }
    }
}
