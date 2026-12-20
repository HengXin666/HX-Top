// The window: frameless and rounded, profile sidebar on the left, the sheet with the current page on the right.
// Its size never follows content: pages fill the sheet and elide or scroll inside it
import QtCore
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import HxUi as Ui

ApplicationWindow {
    id: win
    width: Math.min(1280, Screen.desktopAvailableWidth - 40)
    height: Math.min(820, Screen.desktopAvailableHeight - 40)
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

    // `--page <id>` opens that page first (headless screenshots)
    property string pageId: { const a = Qt.application.arguments, i = a.indexOf("--page"); return i >= 0 && i + 1 < a.length ? a[i + 1] : "overview" }
    readonly property var page: PageRegistry.find(pageId)
    readonly property var badges: Hx.badges
    readonly property bool maximized: visibility === Window.Maximized || visibility === Window.FullScreen
    readonly property bool hiddenNow: !visible || visibility === Window.Minimized || visibility === Window.Hidden
    // pages bind their services' `active` to this: shown, not minimized
    readonly property bool pageShown: !hiddenNow

    // the rail state survives restarts; HX_TOP_SIDEBAR_DEMO=collapsed|expanded sets it without saving (screenshots)
    Settings { id: ui; location: StandardPaths.writableLocation(StandardPaths.ConfigLocation) + "/hx-top/ui.ini"; property bool sidebarCollapsed: false }
    readonly property string sidebarDemo: AppInfo.demo("sidebar")
    readonly property bool sidebarCollapsed: sidebarDemo !== "" ? sidebarDemo === "collapsed" : ui.sidebarCollapsed

    function navigate(id) { pageId = id }
    function toggleMaximized() { maximized ? showNormal() : showMaximized() }

    Binding { target: Hx; property: "windowState"; value: win.hiddenNow ? 2 : win.active ? 0 : 1 }
    // HX-UI-Qt components (chart tooltips, the history chart) follow our light/dark and pink
    Binding { target: Ui.Theme; property: "mode"; value: Theme.dark ? "dark" : "light" }
    Binding { target: Ui.Theme; property: "brandOverride"; value: Theme.pink }

    Connections {
        target: Dialogs
        function onGoRequested(id) { win.navigate(id) }
        function onConfirmEndRequested(pids, title) { killDialog.ask(pids, title) }
        function onToastRequested(text) { toast.show(text) }
        function onAboutRequested() { aboutDialog.open() }
        function onProblemRequested(key) { problemDialog.show(key) }
    }
    Connections { target: Hx; function onToast(text) { toast.show(text) } }
    Connections { target: Storage; function onToast(text) { toast.show(text) } }
    Connections { target: Updater; function onWantsDialog() { updateDialog.open() } }
    Component.onCompleted: {
        Updater.launchCheck()
        const demo = AppInfo.demo("dialog")
        if (demo === "about") aboutDialog.open()
        if (demo === "kill") demoKill.start()
        if (demo === "problem") demoProblem.start()
    }
    Timer { id: demoKill; interval: 3000; onTriggered: killDialog.ask(Hx.summary.endablePids || [], "") }
    // HX_TOP_DIALOG_DEMO=problem opens the first problem's detail (headless screenshots)
    Timer {
        id: demoProblem
        interval: 4000
        onTriggered: {
            if (!Hx.problemRows.count) return restart()
            let pick = Hx.problemRows.get(0)
            for (let i = 0; i < Hx.problemRows.count; ++i)
                if (Hx.problemRows.get(i).endable) { pick = Hx.problemRows.get(i); break }
            problemDialog.show(pick.key)
        }
    }

    Rectangle {
        id: frame
        anchors.fill: parent
        radius: win.maximized ? 0 : Theme.windowRadius
        color: Theme.window
        border.width: win.maximized ? 0 : 1
        border.color: Theme.line
        clip: true

        // the dotted page under everything
        Canvas {
            anchors.fill: parent
            renderStrategy: Canvas.Cooperative
            onPaint: {
                const ctx = getContext("2d")
                ctx.reset()
                ctx.fillStyle = Theme.dots
                for (let y = 10; y < height; y += 18)
                    for (let x = 10; x < width; x += 18)
                        ctx.fillRect(x, y, 1.5, 1.5)
            }
            onWidthChanged: requestPaint()
            onHeightChanged: requestPaint()
            Connections { target: Theme; function onDarkChanged() { parent.requestPaint() } }
        }

        RowLayout {
            anchors.fill: parent
            anchors.margins: 12
            spacing: 12

            Sidebar {
                Layout.preferredWidth: collapsed ? 76 : 256
                Layout.fillHeight: true
                collapsed: win.sidebarCollapsed
                current: win.pageId
                badges: win.badges
                onPicked: id => win.navigate(id)
                onToggle: ui.sidebarCollapsed = !win.sidebarCollapsed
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
                    z: 2
                    onSearch: text => { if (text !== "") win.navigate("processes"); Hx.procQuery = text }
                }

                Loader {
                    id: pageLoader
                    anchors { fill: parent; topMargin: 20; leftMargin: 28; rightMargin: 28; bottomMargin: 20 }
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

        Toast { id: toast; anchors.horizontalCenter: parent.horizontalCenter; y: parent.height - height - 28 }
    }

    KillDialog { id: killDialog }
    AboutDialog { id: aboutDialog }
    ProblemDialog { id: problemDialog }
    UpdateDialog { id: updateDialog }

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
