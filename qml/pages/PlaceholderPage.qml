// Stand-in for a page that is not ported yet
import QtQuick
import QtQuick.Layouts
import HXTop

Item {
    property var entry
    property bool shown

    ColumnLayout {
        anchors.fill: parent
        spacing: 20
        PageHeader { entry: parent.parent.entry; subtitle: "C++ / QML 版正在搬过来" }
        Card {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Text {
                anchors.centerIn: parent
                text: "这一页还没有搬到新界面"
                color: Theme.textFaint
                font.pixelSize: 14
            }
        }
    }
}
