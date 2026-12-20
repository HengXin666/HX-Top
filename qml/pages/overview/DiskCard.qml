// 磁盘: read and write now, room left per filesystem (its level), and each drive's SMART verdict
import QtQuick
import QtQuick.Layouts
import HXTop

Card {
    id: card
    property var dev: ({})
    property var drives: []
    readonly property var disks: dev.disks || []
    readonly property real readRate: disks.reduce((s, x) => s + (x.a || 0), 0)
    readonly property real writeRate: disks.reduce((s, x) => s + (x.b || 0), 0)
    // one row per device (subvolumes share theirs), real sizes only, fullest first
    readonly property var filesystems: {
        const seen = {}, out = []
        for (const f of dev.fs || []) {
            if (f.total < 1073741824 || seen[f.device]) continue
            seen[f.device] = true
            out.push(f)
        }
        return out.sort((a, b) => a.avail / a.total - b.avail / b.total).slice(0, 3)
    }
    readonly property string worst: {
        const st = dev.status || {}
        let lv = Theme.levelRank(st.disk) >= Theme.levelRank(st.storage) ? (st.disk || "normal") : st.storage
        for (const d of drives) {
            const v = card.verdictLevel(d.verdict)
            if (Theme.levelRank(v) > Theme.levelRank(lv)) lv = v
        }
        return lv
    }
    function verdictLevel(v) { return v === "bad" ? "critical" : v === "caution" ? "elevated" : "normal" }

    ColumnLayout {
        anchors { fill: parent; margins: 16 }
        spacing: 8
        PanelHead { title: "磁盘"; level: card.worst; note: card.disks.length + " 块盘"; target: "disk"; Layout.fillWidth: true }
        RowLayout {
            Layout.fillWidth: true
            spacing: 14
            Fact { label: "读"; value: Theme.rate(card.readRate) }
            Fact { label: "写"; value: Theme.rate(card.writeRate) }
            Item { Layout.fillWidth: true }
        }
        Chart {
            Layout.fillWidth: true
            Layout.preferredHeight: 72
            max: 0
            lineWidth: 1.5
            lines: [{ key: "disk", name: "读写合计", series: "disk", main: true }]
        }
        Repeater {
            model: card.filesystems.length
            delegate: Item {
                id: fsRow
                required property int index
                readonly property var fs: card.filesystems[index] || ({})
                readonly property string lv: Hx.level("fsAvail", fs.avail / fs.total)
                Layout.fillWidth: true
                implicitHeight: 32
                RowLayout {
                    anchors { left: parent.left; right: parent.right; top: parent.top }
                    Text { text: fsRow.fs.mount; color: Theme.textDim; font.pixelSize: 12; font.family: Theme.monoFamily; elide: Text.ElideMiddle; Layout.fillWidth: true }
                    Text { text: "剩 " + Theme.bytes(fsRow.fs.avail) + " / " + Theme.bytes(fsRow.fs.total); color: Theme.levelText(fsRow.lv); font.pixelSize: 12; font.family: Theme.monoFamily }
                }
                StackBar {
                    anchors { left: parent.left; right: parent.right; bottom: parent.bottom; bottomMargin: 3 }
                    implicitHeight: 5
                    total: fsRow.fs.total
                    totalText: fsRow.fs.mount + "  共 " + Theme.bytes(fsRow.fs.total) + ", 剩 " + Theme.bytes(fsRow.fs.avail)
                    segments: [{ value: fsRow.fs.total - fsRow.fs.avail, name: "已用", text: Theme.bytes(fsRow.fs.total - fsRow.fs.avail) + " (" + ((fsRow.fs.total - fsRow.fs.avail) / Math.max(fsRow.fs.total, 1) * 100).toFixed(0) + "%)", color: Theme.levelRank(fsRow.lv) >= 1 ? Theme.levelColor(fsRow.lv) : Theme.series.disk }]
                }
                HoverHandler { cursorShape: Qt.PointingHandCursor }
                TapHandler { onTapped: Dialogs.go("storage") }
            }
        }
        Flow {
            Layout.fillWidth: true
            spacing: 6
            Repeater {
                model: card.drives
                delegate: Rectangle {
                    id: drive
                    required property var modelData
                    readonly property string lv: card.verdictLevel(modelData.verdict)
                    width: chip.implicitWidth + 16
                    height: 22
                    radius: 11
                    color: "transparent"
                    border.color: Theme.levelRank(lv) >= 1 ? Theme.levelColor(lv) : Theme.line
                    Row {
                        id: chip
                        anchors.centerIn: parent
                        spacing: 5
                        LevelDot { level: drive.lv; width: 6; height: 6; anchors.verticalCenter: parent.verticalCenter }
                        Text { text: drive.modelData.device.replace("/dev/", "") + " " + drive.modelData.verdict_text; color: Theme.textDim; font.pixelSize: 11 }
                    }
                    HoverHandler { cursorShape: Qt.PointingHandCursor }
                    TapHandler { onTapped: Dialogs.go("storage") }
                }
            }
        }
        Item { Layout.fillHeight: true }
    }
}
