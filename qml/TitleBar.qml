// Drag strip along the top of the sheet: drag moves the window, double click maximizes; the search pill,
// about, minimize, maximize and close
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import QtQuick.Shapes

Item {
    id: bar
    required property var window
    signal search(string text)
    implicitHeight: 58

    DragHandler {
        target: null
        grabPermissions: PointerHandler.TakeOverForbidden
        onActiveChanged: if (active) bar.window.startSystemMove()
    }
    TapHandler {
        acceptedButtons: Qt.LeftButton
        onDoubleTapped: bar.window.toggleMaximized()
    }

    component Icon: Shape {
        id: ic
        property string path
        property color stroke: Theme.textDim
        width: 24
        height: 24
        ShapePath {
            strokeColor: ic.stroke; strokeWidth: 2.2; fillColor: "transparent"
            capStyle: ShapePath.RoundCap; joinStyle: ShapePath.RoundJoin
            PathSvg { path: ic.path }
        }
    }

    component WinButton: Rectangle {
        id: b
        property string path
        property color hoverColor: Theme.surfaceHi
        signal clicked()
        width: 28
        height: 28
        radius: 14
        color: hover.hovered ? hoverColor : "transparent"
        border.color: Theme.line
        Icon { anchors.centerIn: parent; scale: 0.55; path: b.path; stroke: hover.hovered && b.hoverColor === Theme.danger ? "#ffffff" : Theme.textDim }
        HoverHandler { id: hover }
        TapHandler { onTapped: b.clicked() }
    }

    Rectangle {
        id: pill
        anchors { right: buttons.left; rightMargin: 18; top: parent.top; topMargin: 14 }
        width: Math.min(380, bar.width * 0.34)
        height: 32
        radius: 16
        color: Theme.surface
        border.color: field.activeFocus ? Theme.pinkInk : Theme.line
        Icon { id: glass; anchors { left: parent.left; leftMargin: 9; verticalCenter: parent.verticalCenter } scale: 0.6; path: Theme.icon.search; stroke: Theme.textFaint }
        TextInput {
            id: field
            anchors { left: glass.right; right: keys.left; leftMargin: 2; rightMargin: 6; verticalCenter: parent.verticalCenter }
            color: Theme.text
            selectionColor: Theme.pink
            selectedTextColor: Theme.textOnPink
            font.pixelSize: 13
            clip: true
            onTextEdited: bar.search(text)
            Keys.onEscapePressed: { text = ""; bar.search(""); focus = false }
            Text { anchors.fill: parent; visible: !parent.text && !parent.activeFocus; text: "搜索进程, 端口, 项目"; color: Theme.textFaint; font.pixelSize: 13; verticalAlignment: Text.AlignVCenter }
        }
        Row {
            id: keys
            anchors { right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter }
            spacing: 3
            Repeater {
                model: ["ctrl", "K"]
                Rectangle {
                    required property string modelData
                    width: t.implicitWidth + 8; height: 16; radius: 3; color: "transparent"; border.color: Theme.line
                    Text { id: t; anchors.centerIn: parent; text: parent.modelData; color: Theme.textFaint; font.pixelSize: 10; font.family: Theme.monoFamily }
                }
            }
        }
    }
    Shortcut { sequences: ["Ctrl+K", "Ctrl+F"]; onActivated: field.forceActiveFocus() }

    Row {
        id: buttons
        anchors { right: parent.right; top: parent.top; topMargin: 16; rightMargin: 16 }
        spacing: 8
        WinButton { path: Theme.icon.info; onClicked: Dialogs.about() }
        WinButton { path: Theme.icon.minimize; onClicked: bar.window.showMinimized() }
        WinButton {
            path: bar.window.maximized ? Theme.icon.restore : Theme.icon.maximize
            onClicked: bar.window.toggleMaximized()
        }
        WinButton { path: Theme.icon.close; hoverColor: Theme.danger; onClicked: bar.window.close() }
    }
}
