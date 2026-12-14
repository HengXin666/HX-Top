// 应用: totals per app with its child processes, the same numbers as the Processes page's 按应用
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
        PageHeader { entry: page.entry; subtitle: "按应用合计, 数字和进程页的按应用一致" }
        Card {
            Layout.fillWidth: true
            Layout.fillHeight: true
            ListView {
                id: list
                anchors { fill: parent; margins: 6 }
                clip: true
                model: Hx.appRows
                boundsBehavior: Flickable.StopAtBounds
                delegate: GroupRow { required property var row; width: list.width; data_: row; canEnd: false }
            }
        }
    }
}
