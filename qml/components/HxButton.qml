// Our own button: kind "primary" (filled pink, dark text), "secondary" (outlined) or "danger"; no system style reaches it
import QtQuick
import HXTop

Rectangle {
    id: b
    property string text
    property string kind: "secondary"
    signal clicked()

    implicitWidth: label.implicitWidth + 32
    implicitHeight: 34
    radius: Theme.radiusSm
    opacity: enabled ? 1 : 0.45
    color: {
        if (kind === "primary")
            return hover.hovered ? Qt.lighter(Theme.pink, 1.08) : Theme.pink
        if (kind === "danger")
            return hover.hovered ? Qt.darker(Theme.danger, 1.08) : Theme.danger
        return hover.hovered ? Theme.surfaceHi : "transparent"
    }
    border.width: kind === "secondary" ? 1 : 0
    border.color: hover.hovered ? Theme.pinkInk : Theme.line
    Behavior on color { ColorAnimation { duration: Theme.durFast } }

    Text {
        id: label
        anchors.centerIn: parent
        text: b.text
        font.pixelSize: 13
        font.bold: true
        color: b.kind === "primary" ? Theme.textOnPink : b.kind === "danger" ? "#ffffff" : Theme.text
    }
    HoverHandler { id: hover; enabled: b.enabled; cursorShape: Qt.PointingHandCursor }
    // exclusive, so a tappable row under the button does not react too
    TapHandler { enabled: b.enabled; gesturePolicy: TapHandler.ReleaseWithinBounds; onTapped: b.clicked() }
}
