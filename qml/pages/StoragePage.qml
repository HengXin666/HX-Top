// 存储: 健康 (SMART via UDisks2) / 空间地图 (Filelight-style) / 磁盘与清理 (filesystems, where the space went, what can be cleaned)
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import HXTop

Item {
    id: page
    property var entry
    property bool shown
    // `--storage-map` opens 空间地图 and scans right away; HX_TOP_STORAGE_DEMO opens 磁盘与清理 (headless screenshots)
    readonly property bool demoMap: Qt.application.arguments.indexOf("--storage-map") >= 0
    readonly property bool demoClean: AppInfo.demo("storage") !== ""
    property string section: demoMap ? "map" : demoClean ? "clean" : "health"
    Component.onCompleted: {
        if (demoMap) mapModel.scan()
        if (demoClean) Storage.scan()
    }

    StorageHealthService { id: healthSvc }
    DiskMapModel { id: mapModel }
    // leaving the page stops a scan and frees the result
    onShownChanged: if (!shown) { mapModel.cancel(); Storage.release() }
    Component.onDestruction: Storage.release()

    readonly property var subtitles: ({
        health: "硬盘健康，只在打开或点按钮时读取",
        map: "哪些目录占了空间，点扫描才读盘",
        clean: "还剩多少, 空间去了哪, 哪些能安全清掉"
    })

    ColumnLayout {
        anchors.fill: parent
        spacing: 16

        PageHeader { entry: page.entry; subtitle: page.subtitles[page.section] }

        RowLayout {
            spacing: 22
            Repeater {
                model: [{ key: "health", title: "健康" }, { key: "map", title: "空间地图" }, { key: "clean", title: "磁盘与清理" }]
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
                sourceComponent: page.section === "health" ? healthC : page.section === "map" ? mapC : cleanC
            }
        }
    }

    Component { id: healthC; HealthSection { health: healthSvc } }
    Component { id: mapC; SpaceMapSection { map: mapModel } }
    Component { id: cleanC; CleanSection { onScrollTo: y => sv.contentItem.contentY = Math.max(0, Math.min(y, sv.contentItem.contentHeight - sv.availableHeight)) } }
}
