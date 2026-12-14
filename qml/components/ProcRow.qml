// A row of the process list: a group head (icon, name, how many), a member process, or "还有 N 个"
import QtQuick
import QtQuick.Layouts
import QtQuick.Shapes
import HXTop

Item {
    id: r
    property var data_: ({})
    property int selectedPid: 0
    signal pickedPid(int pid)
    readonly property bool head: data_.type === "head"
    readonly property bool proc: data_.type === "proc"
    readonly property bool selected: proc && data_.pid === selectedPid
    implicitHeight: head ? 46 : 34
    Rectangle {
        anchors.fill: parent
        color: r.selected ? Qt.alpha(Theme.pink, Theme.dark ? 0.18 : 0.14) : hover.hovered ? Theme.surfaceHi : "transparent"
    }
    Rectangle { visible: r.head; anchors { left: parent.left; right: parent.right; top: parent.top } height: 1; color: Theme.line }
    RowLayout {
        anchors { fill: parent; leftMargin: 14; rightMargin: 22 }
        spacing: 0
        Shape {
            visible: r.head
            Layout.preferredWidth: 20
            Layout.preferredHeight: 20
            scale: 0.6
            ShapePath {
                strokeColor: Theme.textFaint; strokeWidth: 2.4; fillColor: "transparent"; capStyle: ShapePath.RoundCap
                PathSvg { path: r.data_.expanded ? Theme.icon.chevronDown : Theme.icon.chevronRight }
            }
        }
        AppIcon { visible: r.head; hints: r.data_.hints || []; name: r.data_.name || ""; size: 26; Layout.leftMargin: 6; Layout.rightMargin: 10 }
        Item { visible: r.proc && !r.data_.flat; Layout.preferredWidth: 48 }
        // name and sub share whatever the number columns leave; the columns never move
        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            Text {
                id: nameText
                visible: r.head || r.proc
                anchors.verticalCenter: parent.verticalCenter
                width: Math.min(implicitWidth, parent.width * 0.62)
                text: r.head ? r.data_.name : (r.data_.title || "")
                color: r.selected ? Theme.pinkInk : Theme.text
                font.pixelSize: r.head ? 14 : 13
                font.bold: r.head || r.selected
                elide: Text.ElideRight
            }
            Text {
                visible: r.head || r.proc
                anchors { left: nameText.right; leftMargin: 10; right: parent.right; verticalCenter: parent.verticalCenter }
                text: r.head ? r.data_.sub : r.data_.exe + " · " + r.data_.pid
                color: Theme.textFaint
                font.pixelSize: 11
                font.family: r.proc ? Theme.monoFamily : Theme.fontFamily
                elide: Text.ElideRight
            }
            Text {
                visible: r.data_.type === "more"
                anchors { left: parent.left; leftMargin: 14; verticalCenter: parent.verticalCenter }
                text: r.data_.text || ""
                color: Theme.textFaint
                font.pixelSize: 12
            }
        }
        Num { text: r.head || r.proc ? Theme.bytes(r.data_.mem) : "" }
        Num { text: r.head || r.proc ? Theme.bytes(r.data_.swap) : ""; faint: true }
        Num { text: r.head || r.proc ? r.data_.cores : "" }
        Num { text: r.head ? r.data_.count + " 个" : r.proc ? r.data_.run : ""; w: 96 }
    }
    HoverHandler { id: hover; cursorShape: Qt.PointingHandCursor }
    TapHandler {
        onTapped: {
            if (r.head) Hx.toggleGroup(r.data_.key)
            else if (r.proc) r.pickedPid(r.data_.pid)
            else if (r.data_.type === "more") Hx.expandAll(r.data_.group)
        }
    }
    component Num: Text {
        property int w: 78
        property bool faint: false
        color: faint ? Theme.textDim : Theme.text
        font.pixelSize: 12
        font.bold: r.head
        font.family: Theme.monoFamily
        horizontalAlignment: Text.AlignRight
        Layout.preferredWidth: w
        elide: Text.ElideLeft
    }
}
