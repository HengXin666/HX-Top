// 总览: what needs a look and why, then every device at a glance; each block leads to the page that explains it
import QtQuick
import QtQuick.Layouts
import HXTop

Item {
    id: page
    property var entry
    property bool shown
    readonly property var dev: Hx.dev
    readonly property var sum: Hx.summary
    signal navigate(string id)

    function uptimeText(s) {
        const d = Math.floor(s / 86400), h = Math.floor(s % 86400 / 3600), m = Math.floor(s % 3600 / 60)
        return d > 0 ? d + " 天 " + h + " 时" : h + " 时 " + m + " 分"
    }

    // top users refresh every 5 s while this page is up
    Binding { target: Hx; property: "wantSummary"; value: page.shown }
    // SMART is read once from the cache UDisks keeps, never woken on a timer
    StorageHealthService { id: health; Component.onCompleted: refresh(false) }

    // HX_TOP_OVERVIEW_DEMO=bottom scrolls to the end (headless screenshots)
    Timer {
        running: AppInfo.demo("overview") === "bottom"
        interval: 3000
        onTriggered: flick.contentY = Math.max(0, flick.contentHeight - flick.height)
    }

    // the header stays put so scrolled cards never run under the title bar
    PageHeader {
        id: header
        anchors { left: parent.left; right: parent.right; top: parent.top }
        entry: page.entry
        subtitle: AppInfo.host + "  ·  " + ((page.dev.cpu || {}).name || "") + "  ·  已开机 " + page.uptimeText(Hx.uptime)
    }

    Flickable {
        id: flick
        anchors { left: parent.left; right: parent.right; top: header.bottom; bottom: parent.bottom; topMargin: 14 }
        contentHeight: col.implicitHeight
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        ColumnLayout {
            id: col
            width: parent.width
            spacing: 14

            AttentionCard { Layout.fillWidth: true; dev: page.dev; sum: page.sum }

            SectionHead { title: "现在"; note: "每秒采样 · 颜色: 正常 / 偏高 / 高 / 危险 · 窗口在后台时降频, 最小化时停"; Layout.fillWidth: true; Layout.topMargin: 4 }

            RowLayout {
                id: row1
                Layout.fillWidth: true
                Layout.preferredHeight: 312
                spacing: 14
                CpuCard { dev: page.dev; Layout.fillWidth: true; Layout.fillHeight: true }
                MemoryCard { dev: page.dev; Layout.preferredWidth: Math.max(400, (row1.width - 14) * 0.4); Layout.fillHeight: true }
            }

            RowLayout {
                Layout.fillWidth: true
                Layout.preferredHeight: 292
                spacing: 14
                GpuCard { dev: page.dev; Layout.fillWidth: true; Layout.fillHeight: true; Layout.preferredWidth: 1 }
                DiskCard { dev: page.dev; drives: health.drives; Layout.fillWidth: true; Layout.fillHeight: true; Layout.preferredWidth: 1 }
                NetCard { dev: page.dev; shown: page.shown; Layout.fillWidth: true; Layout.fillHeight: true; Layout.preferredWidth: 1 }
            }

            RowLayout {
                id: row3
                Layout.fillWidth: true
                Layout.preferredHeight: 300
                spacing: 14
                PowerCard { dev: page.dev; drives: health.drives; Layout.preferredWidth: Math.max(340, (row3.width - 14) * 0.4); Layout.fillHeight: true }
                TopCard { sum: page.sum; Layout.fillWidth: true; Layout.fillHeight: true }
            }
            Item { implicitHeight: 6 }
        }
    }
}
