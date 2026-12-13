// A bordered surface; content goes inside with its own margins
import QtQuick
import HXTop

Rectangle {
    radius: Theme.radius
    color: Theme.surface
    border.color: Theme.line
    clip: true
}
