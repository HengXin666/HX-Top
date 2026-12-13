// The window: frameless and rounded, profile sidebar on the left, the sheet with the current page on the right.
// Its size never follows content: pages fill the sheet and elide or scroll inside it
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

ApplicationWindow {
    id: win
    width: 1280
    height: 800
    minimumWidth: 980
    minimumHeight: 620
    visible: true
    flags: Qt.Window | Qt.FramelessWindowHint
    color: "transparent"
    title: "HX-Top"
    font.family: Theme.fontFamily
    palette.window: Theme.sheet
    palette.windowText: Theme.text
    palette.base: Theme.surface
    palette.text: Theme.text
    palette.button: Theme.surface
    palette.buttonText: Theme.text
    palette.highlight: Theme.pink
    palette.highlightedText: Theme.textOnPink

    property string pageId: "overview"
    readonly property var page: PageRegistry.find(pageId)
    // id -> short text next to a sidebar entry, filled by services
    property var badges: ({})
    readonly property bool maximized: visibility === Window.Maximized || visibility === Window.FullScreen
    // pages bind their services' `active` to this: shown, not minimized
    readonly property bool pageShown: visible && visibility !== Window.Minimized

    function navigate(id) { pageId = id }
    function toggleMaximized() { maximized ? showNormal() : showMaximized() }

    Rectangle {
        id: frame
        anchors.fill: parent
        radius: win.maximized ? 0 : Theme.windowRadius
        color: Theme.window
        border.width: win.maximized ? 0 : 1
        border.color: Theme.line
        clip: true

        RowLayout {
            anchors.fill: parent
            anchors.margins: 12
            spacing: 12

            Sidebar {
                Layout.preferredWidth: 256
                Layout.fillHeight: true
                current: win.pageId
                badges: win.badges
                onPicked: id => win.navigate(id)
            }

            Rectangle {
                id: sheet
                Layout.fillWidth: true
                Layout.fillHeight: true
                radius: Theme.radiusLg
                color: Theme.sheet
                border.color: Theme.line
                clip: true

                TitleBar {
                    id: bar
                    window: win
                    anchors { left: parent.left; right: parent.right; top: parent.top }
                }

                Loader {
                    id: pageLoader
                    anchors { fill: parent; topMargin: 8; leftMargin: 28; rightMargin: 28; bottomMargin: 20 }
                    source: Qt.resolvedUrl(win.page.file)
                    onLoaded: {
                        if (item.hasOwnProperty("entry"))
                            item.entry = Qt.binding(() => win.page)
                        if (item.hasOwnProperty("shown"))
                            item.shown = Qt.binding(() => win.pageShown)
                    }
                }
            }
        }
    }

    // edge resizing of the frameless window
    component Edge: MouseArea {
        property int edges
        hoverEnabled: true
        enabled: !win.maximized
        onPressed: win.startSystemResize(edges)
    }
    Edge { edges: Qt.LeftEdge; x: 0; y: 10; width: 6; height: parent.height - 20; cursorShape: Qt.SizeHorCursor }
    Edge { edges: Qt.RightEdge; x: parent.width - 6; y: 10; width: 6; height: parent.height - 20; cursorShape: Qt.SizeHorCursor }
    Edge { edges: Qt.TopEdge; x: 10; y: 0; width: parent.width - 20; height: 6; cursorShape: Qt.SizeVerCursor }
    Edge { edges: Qt.BottomEdge; x: 10; y: parent.height - 6; width: parent.width - 20; height: 6; cursorShape: Qt.SizeVerCursor }
    Edge { edges: Qt.LeftEdge | Qt.TopEdge; width: 12; height: 12; cursorShape: Qt.SizeFDiagCursor }
    Edge { edges: Qt.RightEdge | Qt.BottomEdge; x: parent.width - 12; y: parent.height - 12; width: 12; height: 12; cursorShape: Qt.SizeFDiagCursor }
    Edge { edges: Qt.RightEdge | Qt.TopEdge; x: parent.width - 12; width: 12; height: 12; cursorShape: Qt.SizeBDiagCursor }
    Edge { edges: Qt.LeftEdge | Qt.BottomEdge; y: parent.height - 12; width: 12; height: 12; cursorShape: Qt.SizeBDiagCursor }
}
