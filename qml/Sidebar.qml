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
                    text: AppInfo.host + "  ·  " + AppInfo.os
                    color: Theme.textDim
                    font.pixelSize: 12
                    elide: Text.ElideRight
                }
            }
        }

        Flickable {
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
