// The running clean inline above the list: items done / total, space freed, the path being handled and a stop button;
// then what happened, until dismissed. The work runs on its own thread, the page stays usable
import QtQuick
import QtQuick.Layouts
import HXTop

Card {
    id: c
    readonly property var p: Storage.cleanProgress
    readonly property var r: Storage.cleanResult
    readonly property bool running: Storage.cleanState === "cleaning"
    readonly property real frac: running ? (p.total > 0 ? p.done / p.total : 0) : 1
    implicitHeight: col.implicitHeight + 32

    ColumnLayout {
        id: col
        anchors { left: parent.left; right: parent.right; top: parent.top; margins: 16 }
        spacing: 10

        RowLayout {
            Layout.fillWidth: true
            spacing: 12
            Mascot { mood: c.running ? "busy" : (c.r.untouched || 0) > 0 ? "concerned" : "happy"; Layout.preferredWidth: 44; Layout.preferredHeight: 44 }
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 2
                Text {
                    textFormat: Text.StyledText
                    text: c.running
                          ? (c.p.mode === "permanent" ? "正在永久删除" : "正在移到回收站") + "  <font color=\"" + Theme.pinkInk + "\">" + c.p.done + " / " + c.p.total + "</font> 项"
                          : (c.r.cancelled ? "停下了 · " : "清理完成 · ") + c.r.verb + " " + c.r.removed + " 项"
                    color: Theme.text; font.pixelSize: 15; font.bold: true
                }
                Text {
                    text: c.running
                          ? "已腾出 " + Theme.bytes(c.p.freed || 0) + " · 共 " + Theme.bytes(c.p.bytesTotal || 0) + ((c.p.problems || 0) > 0 ? " · " + c.p.problems + " 项没动" : "")
                          : "腾出 " + Theme.bytes(c.r.freed || 0) + " · 用了 " + (c.r.secs || 0).toFixed(1) + " 秒" + ((c.r.untouched || 0) > 0 ? " · " + c.r.untouched + " 项没动" : "") + ((c.r.skipped || 0) > 0 ? " · " + c.r.skipped + " 项没处理, 还在列表里" : "") + (c.r.trash ? " · 可以在回收站里找回" : "")
                    color: Theme.textDim; font.pixelSize: 12; font.family: Theme.monoFamily
                    elide: Text.ElideRight; Layout.fillWidth: true
                }
            }
            HxButton { visible: c.running; text: "停止"; onClicked: Storage.cancelClean() }
            HxButton { visible: !c.running; text: "重新扫描"; onClicked: Storage.scan() }
            HxButton { visible: !c.running; kind: "primary"; text: "知道了"; onClicked: Storage.dismissResult() }
        }

        // done / total; turns green when it is over
        Rectangle {
            Layout.fillWidth: true
            height: 8
            radius: 4
            color: Theme.line
            Rectangle {
                width: parent.width * Math.min(Math.max(c.frac, 0), 1)
                height: parent.height
                radius: 4
                color: c.running ? Theme.pink : (c.r.untouched || 0) > 0 ? Theme.warn : Theme.good
                Behavior on width { NumberAnimation { duration: Theme.durMed } }
            }
        }

        RowLayout {
            visible: c.running
            Layout.fillWidth: true
            spacing: 8
            Text { text: "正在处理"; color: Theme.textFaint; font.pixelSize: 11 }
            Text { text: c.p.current || "…"; color: Theme.textDim; font.pixelSize: 11; font.family: Theme.monoFamily; elide: Text.ElideMiddle; Layout.fillWidth: true }
            Text { text: Theme.bytes(c.p.bytesDone || 0) + " / " + Theme.bytes(c.p.bytesTotal || 0); color: Theme.textFaint; font.pixelSize: 11; font.family: Theme.monoFamily }
        }

        Repeater {
            model: c.running ? [] : (c.r.issues || [])
            delegate: RowLayout {
                required property var modelData
                Layout.fillWidth: true
                spacing: 8
                Text { text: modelData.path; color: Theme.textDim; font.pixelSize: 11; font.family: Theme.monoFamily; elide: Text.ElideMiddle; Layout.maximumWidth: c.width * 0.5 }
                Text { text: modelData.why; color: Theme.warn; font.pixelSize: 11; elide: Text.ElideRight; Layout.fillWidth: true }
            }
        }
    }
}
