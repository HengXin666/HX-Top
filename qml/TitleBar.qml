// Drag strip along the top of the sheet: drag moves the window, double click maximizes; minimize, maximize, close
import QtQuick
import QtQuick.Layouts
import QtQuick.Shapes

Item {
    id: bar
    required property var window
    implicitHeight: 52

    DragHandler {
        target: null
        grabPermissions: PointerHandler.TakeOverForbidden
        onActiveChanged: if (active) bar.window.startSystemMove()
    }
    TapHandler {
        acceptedButtons: Qt.LeftButton
        onDoubleTapped: bar.window.toggleMaximized()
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
        Shape {
            anchors.centerIn: parent
            width: 24
            height: 24
            scale: 0.55
            ShapePath {
                strokeColor: Theme.textDim
                strokeWidth: 2.4
                fillColor: "transparent"
                capStyle: ShapePath.RoundCap
                joinStyle: ShapePath.RoundJoin
                PathSvg { path: b.path }
            }
        }
        HoverHandler { id: hover }
        TapHandler { onTapped: b.clicked() }
    }

    Row {
        anchors { right: parent.right; top: parent.top; topMargin: 14; rightMargin: 16 }
        spacing: 8
        WinButton { path: Theme.icon.minimize; onClicked: bar.window.showMinimized() }
        WinButton {
            path: bar.window.maximized ? Theme.icon.restore : Theme.icon.maximize
            onClicked: bar.window.toggleMaximized()
        }
        WinButton { path: Theme.icon.close; hoverColor: Theme.danger; onClicked: bar.window.close() }
    }
}
