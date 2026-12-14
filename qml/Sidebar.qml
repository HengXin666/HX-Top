// Profile card (always the calm head, it is the brand) and the page list built from PageRegistry
import QtQuick
import QtQuick.Layouts
import HXTop

Item {
    id: side
    property string current
    property var badges: ({})
    signal picked(string id)

    ColumnLayout {
        anchors.fill: parent
        spacing: 18

        Rectangle {
            Layout.fillWidth: true
            implicitHeight: profile.implicitHeight + 28
            radius: Theme.radiusLg
            color: Theme.sheet
            border.color: Theme.line
            ColumnLayout {
                id: profile
                anchors { fill: parent; margins: 14 }
                spacing: 10
                RowLayout {
                    spacing: 12
                    Image {
                        source: "qrc:/assets/head-calm.png"
                        sourceSize: Qt.size(112, 112)
                        Layout.preferredWidth: 52
                        Layout.preferredHeight: 52
                        fillMode: Image.PreserveAspectFit
                        smooth: true
                    }
                    ColumnLayout {
                        spacing: 2
                        Text { text: "HX-Top"; color: Theme.text; font.pixelSize: 22; font.bold: true }
                        Text { text: "きょうも かるく いこう"; color: Theme.textFaint; font.pixelSize: 12 }
                    }
                }
                Rectangle { Layout.fillWidth: true; height: 1; color: Theme.line }
                Text {
                    Layout.fillWidth: true
                    text: AppInfo.host + "  ·  " + AppInfo.os + (Hx.hasAnalysis ? "  ·  " + Hx.summary.procCount + " 个进程" : "")
                    color: Theme.textDim
                    font.pixelSize: 12
                    elide: Text.ElideRight
                }
                RowLayout {
                    visible: (Hx.summary.running || []).length > 0
                    spacing: 6
                    Layout.fillWidth: true
                    clip: true
                    Text { text: "在跑"; color: Theme.textFaint; font.pixelSize: 11 }
                    Repeater {
                        model: Hx.summary.running || []
                        delegate: Rectangle {
                            required property string modelData
                            implicitWidth: Math.min((profile.width - 40) / 3 - 6, chipText.implicitWidth + 16)
                            implicitHeight: 22
                            radius: 11
                            color: "transparent"
                            border.color: Theme.line
                            Text { id: chipText; anchors.centerIn: parent; width: parent.width - 12; text: parent.modelData; color: Theme.textDim; font.pixelSize: 11; elide: Text.ElideRight; horizontalAlignment: Text.AlignHCenter }
                        }
                    }
                }
            }
        }

        Flickable {
            id: navFlick
            Layout.fillWidth: true
            Layout.fillHeight: true
            contentHeight: nav.implicitHeight
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            ColumnLayout {
                id: nav
                width: parent.width
                spacing: 2
                Repeater {
                    model: PageRegistry.groups
                    delegate: ColumnLayout {
                        id: group
                        required property var modelData
                        Layout.fillWidth: true
                        spacing: 2
                        Text {
                            Layout.topMargin: 8
                            Layout.bottomMargin: 6
                            text: group.modelData.title + (group.modelData.kana ? "  ·  " + group.modelData.kana : "")
                            color: Theme.textFaint
                            font.pixelSize: 11
                            font.letterSpacing: 1
                        }
                        Repeater {
                            model: PageRegistry.pages.filter(p => p.group === group.modelData.key)
                            delegate: NavItem {
                                required property var modelData
                                Layout.fillWidth: true
                                text: modelData.title
                                badge: side.badges[modelData.badge] ?? ""
                                selected: side.current === modelData.id
                                onClicked: side.picked(modelData.id)
                            }
                        }
                    }
                }
            }
        }

        Rectangle { Layout.fillWidth: true; height: 1; color: Theme.line }
        GridLayout {
            Layout.fillWidth: true
            columns: 2
            rowSpacing: 6
            readonly property var bat: (Hx.dev.bats || []).length ? Hx.dev.bats[0] : null
            Text { visible: parent.bat !== null; text: "电池"; color: Theme.textFaint; font.pixelSize: 11 }
            Text {
                visible: parent.bat !== null
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignRight
                text: parent.bat ? (parent.bat.energy !== undefined ? Math.round(parent.bat.energy) + " Wh · " : "") + parent.bat.state : ""
                color: Theme.textDim; font.pixelSize: 11; font.family: Theme.monoFamily
            }
            Text { text: "采集"; color: Theme.textFaint; font.pixelSize: 11 }
            Text { Layout.fillWidth: true; horizontalAlignment: Text.AlignRight; text: "每秒 · 后台降频"; color: Theme.textDim; font.pixelSize: 11 }
        }
    }

    // TOC-line entry: a short line that grows and turns pink when selected
    component NavItem: Item {
        id: item
        property string text
        property string badge
        property bool selected
        signal clicked()
        implicitHeight: 33
        Rectangle {
            id: tick
            anchors.verticalCenter: parent.verticalCenter
            width: item.selected ? 34 : 12
            height: 2
            radius: 1
            color: item.selected ? Theme.pink : Theme.textFaint
            Behavior on width { NumberAnimation { duration: Theme.durMed; easing.type: Easing.OutCubic } }
        }
        Text {
            anchors { left: tick.right; leftMargin: 12; verticalCenter: parent.verticalCenter }
            text: item.text
            color: item.selected || hover.hovered ? Theme.text : Theme.textDim
            font.pixelSize: 14
            font.bold: item.selected
        }
        Text {
            anchors { right: parent.right; rightMargin: 6; verticalCenter: parent.verticalCenter }
            text: item.badge
            color: item.selected ? Theme.pinkInk : Theme.textFaint
            font.family: Theme.monoFamily
            font.pixelSize: 11
        }
        HoverHandler { id: hover; cursorShape: Qt.PointingHandCursor }
        TapHandler { onTapped: item.clicked() }
    }
}
