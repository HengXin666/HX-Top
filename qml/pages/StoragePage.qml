// 存储: 磁盘与清理 (filesystems, where the space went, what can be cleaned)
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import HXTop

Item {
    id: page
    property var entry
    property bool shown
    property string section: "clean"
    // leaving the page stops a scan and frees the result
    onShownChanged: if (!shown) Storage.release()
    Component.onDestruction: Storage.release()
    Component.onCompleted: if (AppInfo.demo("storage") !== "") Storage.scan()

    ColumnLayout {
        anchors.fill: parent
        spacing: 16
        PageHeader { entry: page.entry; subtitle: "还剩多少, 空间去了哪, 哪些能安全清掉" }
        RowLayout {
            spacing: 22
            Repeater {
                model: [{ key: "clean", title: "磁盘与清理" }]
                Column {
                    required property var modelData
                    spacing: 6
                    Text {
                        text: modelData.title
                        font.pixelSize: 15
                        font.bold: page.section === modelData.key
                        color: page.section === modelData.key ? Theme.text : Theme.textDim
                        TapHandler { onTapped: page.section = modelData.key }
                        HoverHandler { cursorShape: Qt.PointingHandCursor }
                    }
                    Rectangle { width: parent.width; height: 2; radius: 1; color: page.section === modelData.key ? Theme.pink : "transparent" }
                }
            }
        }
        ScrollView {
            id: sv
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            contentWidth: availableWidth
            Loader {
                width: sv.availableWidth
                sourceComponent: cleanC
            }
        }
    }
    Component { id: cleanC; CleanSection {} }
}
