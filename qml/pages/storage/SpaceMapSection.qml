// 空间地图: scan on demand, sunburst with drill down and breadcrumbs, ranked list / treemap toggle.
import QtQuick
import QtQuick.Layouts
import HXTop

Item {
    id: root
    required property var map          // DiskMapModel
    readonly property var palette: [Theme.pink, Theme.violet, Theme.sky, Theme.polka, Theme.brown, Theme.cream]
    readonly property color otherColor: Qt.tint(Theme.textFaint, Qt.rgba(Theme.surface.r, Theme.surface.g, Theme.surface.b, 0.45))
    property string mode: "list"       // list | treemap
    implicitHeight: col.implicitHeight

    ColumnLayout {
        id: col
        width: parent.width
        spacing: 12

        RowLayout {
            spacing: 8
            Layout.fillWidth: true
            HxButton { kind: "primary"; text: root.map.scanning ? "停止" : (root.map.hasData ? "重新扫描" : "扫描 " + root.map.root); onClicked: root.map.scanning ? root.map.cancel() : root.map.scan(root.map.root) }
            HxButton { text: "上一级"; visible: root.map.breadcrumbs.length > 1; onClicked: root.map.up() }
            HxButton { text: "在 Dolphin 中打开"; visible: root.map.hasData; onClicked: root.map.openInFileManager(sun.hovered ? sun.hovered.path : root.map.currentPath) }
            Item { Layout.fillWidth: true }
            HxButton { text: "排行"; kind: root.mode === "list" ? "primary" : "secondary"; onClicked: root.mode = "list" }
            HxButton { text: "方块图"; kind: root.mode === "treemap" ? "primary" : "secondary"; onClicked: root.mode = "treemap" }
        }

        Text {
            Layout.fillWidth: true
            color: Theme.textDim; font.pixelSize: 12; elide: Text.ElideRight
            text: root.map.scanning ? "正在扫描 · " + root.map.progressText
                 : root.map.hasData ? root.map.summaryText : "只在你点扫描时读磁盘，只扫同一个文件系统，可以随时停止"
        }

        Flow { // breadcrumbs
            Layout.fillWidth: true
            spacing: 4
            visible: root.map.hasData
            Repeater {
                model: root.map.breadcrumbs
                Row {
                    spacing: 4
                    Text { text: index > 0 ? "/" : ""; color: Theme.textDim; font.pixelSize: 13 }
                    Text {
                        text: modelData.name; font.pixelSize: 13
                        color: index === root.map.breadcrumbs.length - 1 ? Theme.text : Theme.pinkInk
                        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: root.map.crumb(index) }
                    }
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 18
            visible: root.map.hasData

            Item {
                Layout.preferredWidth: Math.min(460, root.width * 0.52)
                Layout.preferredHeight: Layout.preferredWidth
                Sunburst {
                    id: sun
                    anchors.fill: parent
                    segments: root.map.segments
                    rings: root.map.maxDepth
                    colors: root.palette
                    sheet: Theme.surface; ink: Theme.text; muted: Theme.textDim; otherColor: root.otherColor
                    centerTitle: hovered ? hovered.name : root.map.currentName
                    centerValue: hovered ? hovered.sizeText : root.map.currentSizeText
                    centerSub: hovered ? (hovered.other ? hovered.path : (hovered.share * 100).toFixed(1) + " % · " + (hovered.dir ? "目录" : "文件"))
                                       : root.map.currentFilesText
                    onActivated: s => { if (s.dir) root.map.drill(s.id) }
                    onCenterClicked: root.map.up()
                }
                Text {
                    anchors.top: parent.bottom; anchors.topMargin: 4; width: parent.width
                    horizontalAlignment: Text.AlignHCenter; elide: Text.ElideMiddle
                    color: Theme.textDim; font.pixelSize: 11
                    text: sun.hovered && !sun.hovered.other ? sun.hovered.path : "点目录进入 · 点中心或右键返回上一级"
                }
            }

            Item {
                Layout.fillWidth: true
                Layout.preferredHeight: Math.min(460, root.width * 0.52)

                ListView {
                    id: list
                    anchors.fill: parent
                    visible: root.mode === "list"
                    clip: true
                    model: root.map.ranked
                    spacing: 2
                    delegate: Rectangle {
                        width: list.width; height: 34; radius: 8
                        color: rma.containsMouse ? Theme.surfaceHi : "transparent"
                        Rectangle { // share bar, flat
                            anchors.left: parent.left; anchors.bottom: parent.bottom; height: 3; radius: 1.5
                            width: parent.width * modelData.share
                            color: modelData.other ? root.otherColor : root.palette[index % root.palette.length]
                        }
                        Text { anchors.left: parent.left; anchors.leftMargin: 8; anchors.verticalCenter: parent.verticalCenter
                               width: parent.width - 180; elide: Text.ElideMiddle; font.pixelSize: 13; color: Theme.text
                               text: modelData.name + (modelData.dir ? "/" : "") }
                        Text { anchors.right: parent.right; anchors.rightMargin: 8; anchors.verticalCenter: parent.verticalCenter
                               font.pixelSize: 13; color: Theme.text; font.features: { "tnum": 1 }
                               text: modelData.sizeText + "   " + (modelData.share * 100).toFixed(1) + " %" }
                        MouseArea { id: rma; anchors.fill: parent; hoverEnabled: true; acceptedButtons: Qt.LeftButton | Qt.MiddleButton
                                    cursorShape: modelData.dir ? Qt.PointingHandCursor : Qt.ArrowCursor
                                    onClicked: m => m.button === Qt.MiddleButton ? root.map.openInFileManager(modelData.path)
                                                                                 : (modelData.dir ? root.map.drill(modelData.id) : undefined) }
                    }
                }

                Item {
                    id: tm
                    anchors.fill: parent
                    visible: root.mode === "treemap"
                    property var tiles: visible && root.map.hasData && width > 0 ? root.map.tiles(width, height) : []
                    Connections { target: root.map; function onViewChanged() { tm.tiles = tm.visible ? root.map.tiles(tm.width, tm.height) : [] } }
                    Repeater {
                        model: tm.tiles
                        Rectangle {
                            x: modelData.x + 1; y: modelData.y + 1; width: Math.max(0, modelData.w - 2); height: Math.max(0, modelData.h - 2)
                            radius: 6
                            color: modelData.other ? root.otherColor : Qt.tint(root.palette[modelData.index % root.palette.length], Qt.rgba(1, 1, 1, tma.containsMouse ? 0 : 0.18))
                            Text { anchors.fill: parent; anchors.margins: 6; visible: parent.width > 60 && parent.height > 34
                                   text: modelData.name + "\n" + modelData.sizeText; color: "#1f1f2a"; font.pixelSize: 12; elide: Text.ElideRight; wrapMode: Text.NoWrap }
                            MouseArea { id: tma; anchors.fill: parent; hoverEnabled: true; cursorShape: modelData.dir ? Qt.PointingHandCursor : Qt.ArrowCursor
                                        onClicked: if (modelData.dir) root.map.drill(modelData.id) }
                        }
                    }
                }
            }
        }
    }
}
