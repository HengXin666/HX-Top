// An app's theme icon, or a monogram on a tinted tile when the theme has none
import QtQuick
import HXTop

Rectangle {
    id: tile
    property var hints: []
    property string name
    property int size: 28
    readonly property string icon: hints && hints.length ? Hx.iconFor(hints) : ""
    width: size
    height: size
    radius: size / 2
    color: icon ? "transparent" : Qt.alpha(tint, Theme.dark ? 0.22 : 0.16)
    readonly property color tint: [Theme.pink, Theme.violet, Theme.sky, Theme.polka, Theme.brown, Theme.cream][Math.abs(hash(name)) % 6]
    function hash(s) { let h = 0; for (let i = 0; i < s.length; ++i) h = (h * 31 + s.charCodeAt(i)) | 0; return h }
    Image {
        anchors.fill: parent
        visible: tile.icon !== ""
        source: tile.icon ? "image://icon/" + tile.icon : ""
        sourceSize: Qt.size(tile.size * 2, tile.size * 2)
        asynchronous: true
        smooth: true
    }
    Text {
        anchors.centerIn: parent
        visible: tile.icon === ""
        text: Hx.monogram(tile.name, 2)
        color: tile.tint
        font.pixelSize: tile.size * 0.4
        font.bold: true
    }
}
