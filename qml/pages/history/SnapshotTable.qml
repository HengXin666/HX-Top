// One recorded moment: when, why, the machine's load, then its top processes (CPU first, then the largest by
// memory) with user, parent and command line; hovering a row shows the full command and executable
import QtQuick
import QtQuick.Layouts
import HXTop
import HxUi as Ui

Card {
    id: card
    property var snap: ({})
    readonly property var procs: snap.top || []
    readonly property real maxCpu: procs.reduce((m, p) => Math.max(m, p.cpu), 0.01)

    ColumnLayout {
        anchors { fill: parent; margins: 14 }
        spacing: 8
        RowLayout {
            Layout.fillWidth: true
            spacing: 10
            Text {
                text: card.snap.t ? Qt.formatDateTime(new Date(card.snap.t * 1000), "MM-dd hh:mm:ss") : "选一个时刻"
                color: Theme.text
                font.pixelSize: 16
                font.bold: true
                font.family: Theme.monoFamily
            }
            Chip {
                visible: !!card.snap.t
                text: card.snap.why === "spike" ? "尖峰补记" : "定时"
            }
            Text {
                Layout.fillWidth: true
                visible: !!card.snap.t
                text: "前 " + Math.round(card.snap.secs || 0) + " 秒平均 · 处理器 " + (card.snap.cpu || 0).toFixed(1) + " / " + (card.snap.threads || 0)
                      + " 核 · 内存 " + Ui.HxUtil.formatBytes(card.snap.memUsed || 0) + " / " + Ui.HxUtil.formatBytes(card.snap.memTotal || 0)
                      + (card.snap.by === "timer" ? " · 后台定时器" : " · HX-Top")
                color: Theme.textDim
                font.pixelSize: 12
                elide: Text.ElideRight
            }
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: 10
            Repeater {
                model: [["进程", -1], ["用户", 70], ["处理器", 110], ["内存", 76], ["父进程", 150]]
                delegate: Text {
                    required property var modelData
                    Layout.fillWidth: modelData[1] < 0
                    Layout.preferredWidth: modelData[1] < 0 ? -1 : modelData[1]
                    text: modelData[0]
                    color: Theme.textFaint
                    font.pixelSize: 11
                }
            }
        }
        ListView {
            id: rows
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            model: card.procs
            boundsBehavior: Flickable.StopAtBounds
            delegate: Item {
                id: row
                required property var modelData
                required property int index
                width: rows.width
                height: 40
                Rectangle { anchors.fill: parent; radius: 6; color: hover.hovered ? Theme.surfaceHi : "transparent" }
                RowLayout {
                    anchors { fill: parent; leftMargin: 4; rightMargin: 4 }
                    spacing: 10
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 0
                        Text {
                            text: row.modelData.name + "  " + row.modelData.pid
                            color: Theme.text
                            font.pixelSize: 13
                            font.bold: row.index < 3 && row.modelData.cpu >= 0.05
                            elide: Text.ElideRight
                            Layout.fillWidth: true
                        }
                        Text {
                            text: row.modelData.cmd || row.modelData.exe || "(内核线程)"
                            color: Theme.textFaint
                            font.pixelSize: 11
                            font.family: Theme.monoFamily
                            elide: Text.ElideRight
                            Layout.fillWidth: true
                        }
                    }
                    Text { Layout.preferredWidth: 70; text: row.modelData.user; color: Theme.textDim; font.pixelSize: 12; elide: Text.ElideRight }
                    Item {
                        Layout.preferredWidth: 110
                        implicitHeight: 30
                        Text {
                            text: row.modelData.cpu.toFixed(2) + " 核"
                            color: Theme.text
                            font.pixelSize: 12
                            font.family: Theme.monoFamily
                        }
                        Rectangle {
                            anchors.bottom: parent.bottom
                            width: parent.width * row.modelData.cpu / card.maxCpu
                            height: 3
                            radius: 1.5
                            color: Theme.series.cpu
                        }
                    }
                    Text { Layout.preferredWidth: 76; text: Ui.HxUtil.formatBytes(row.modelData.rss); color: Theme.textDim; font.pixelSize: 12; font.family: Theme.monoFamily }
                    Text {
                        Layout.preferredWidth: 150
                        text: row.modelData.parent ? row.modelData.parent + " " + row.modelData.ppid : String(row.modelData.ppid)
                        color: Theme.textDim
                        font.pixelSize: 12
                        elide: Text.ElideRight
                    }
                }
                HoverHandler { id: hover }
                Ui.Tooltip {
                    shown: hover.hovered
                    delay: 250
                    text: (row.modelData.cmd || "(内核线程, 没有命令行)") + (row.modelData.exe ? "\n" + row.modelData.exe : "")
                          + "\n" + row.modelData.cpu.toFixed(3) + " 核 · " + Ui.HxUtil.formatBytes(row.modelData.rss)
                }
            }
        }
    }
}
