// 来源: every process grouped under the agent, editor, terminal, app or service that started it
import QtQuick
import QtQuick.Layouts
import HXTop

Item {
    id: page
    property var entry
    property bool shown
    Binding { target: Hx; property: "wantProcesses"; value: page.shown; restoreMode: Binding.RestoreValue }
    ColumnLayout {
        anchors.fill: parent
        spacing: 14
        PageHeader { entry: page.entry; subtitle: (Hx.summary.sourceCount || 0) + " 组, 每个进程归到启动它的 Agent, 编辑器, 终端, 应用或服务" }
        Card {
            Layout.fillWidth: true
            Layout.fillHeight: true
            ListView {
                id: list
                anchors { fill: parent; margins: 6 }
                clip: true
                model: Hx.originRows
                boundsBehavior: Flickable.StopAtBounds
                delegate: GroupRow { required property var row; width: list.width; data_: row }
            }
        }
    }
}
