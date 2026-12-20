// Profile card (always the calm head, it is the brand) and the page list built from PageRegistry. Each entry shows
// its live value, a status dot in its level colour and, for devices, an 85 s sparkline. Collapsed it is a rail that
// keeps the dot and the value of every entry
import QtQuick
import QtQuick.Layouts
import QtQuick.Shapes
import HXTop

Item {
    id: side
    property string current
    property var badges: ({})
    property bool collapsed
    signal picked(string id)
    signal toggle()

    readonly property var dev: Hx.dev
    readonly property var status: dev.status || ({})
    readonly property int problems: Hx.hasAnalysis ? (Hx.summary.problemCount || 0) : 0
    readonly property int attention: (dev.findings || []).length + problems
    // the worst level anywhere, for the overview entry and the summary line
    readonly property string worst: {
        let w = problems > 0 ? "elevated" : "normal"
        for (const k in status) if (Theme.levelRank(status[k]) > Theme.levelRank(w)) w = status[k]
        return w
    }
    readonly property var sparks: ({
        cpu: { key: "cpu", series: "cpu", max: 100 },
        memory: { key: "mem", series: "mem", max: 100 },
        gpu: { key: "gpu", series: "gpu", max: 100 },
        disk: { key: "disk", series: "disk", max: 0 },
        network: { key: "net", series: "net", max: 0 },
        battery: { key: "bat", series: "bat", max: 100 }
    })

    function levelOf(id) {
        if (id === "overview") return worst
        if (id === "problems") return problems > 0 ? "elevated" : "normal"
        return status[id] || ""
    }
    function valueOf(id) {
        if (id === "overview") return attention > 0 ? attention + " 项" : ""
        return badges[PageRegistry.find(id).badge] ?? ""
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 14

        Rectangle {
            Layout.fillWidth: true
            implicitHeight: side.collapsed ? 64 : profile.implicitHeight + 28
            radius: Theme.radiusLg
            color: Theme.sheet
            border.color: Theme.line
            Image {
                visible: side.collapsed
                anchors.centerIn: parent
                source: "qrc:/assets/head-calm.png"
                sourceSize: Qt.size(96, 96)
                width: 44
                height: 44
                fillMode: Image.PreserveAspectFit
                smooth: true
                HoverHandler { cursorShape: Qt.PointingHandCursor }
                TapHandler { onTapped: side.toggle() }
            }
            ColumnLayout {
                id: profile
                visible: !side.collapsed
                anchors { fill: parent; margins: 14 }
                spacing: 10
                RowLayout {
                    spacing: 12
                    Image {
                        source: "qrc:/assets/head-calm.png"
                        sourceSize: Qt.size(112, 112)
                        Layout.preferredWidth: 48
                        Layout.preferredHeight: 48
                        fillMode: Image.PreserveAspectFit
                        smooth: true
                    }
                    ColumnLayout {
                        spacing: 2
                        Layout.fillWidth: true
                        Text { text: "HX-Top"; color: Theme.text; font.pixelSize: 22; font.bold: true }
                        Text { text: "きょうも かるく いこう"; color: Theme.textFaint; font.pixelSize: 12 }
                    }
                    Collapse { Layout.alignment: Qt.AlignTop }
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
            Layout.fillWidth: true
            Layout.fillHeight: true
            contentHeight: nav.implicitHeight
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            ColumnLayout {
                id: nav
                width: parent.width
                spacing: side.collapsed ? 0 : 1
                Repeater {
                    model: PageRegistry.groups
                    delegate: ColumnLayout {
                        id: group
                        required property var modelData
                        Layout.fillWidth: true
                        spacing: side.collapsed ? 0 : 1
                        Text {
                            visible: !side.collapsed
                            Layout.topMargin: 6
                            Layout.bottomMargin: 4
                            text: group.modelData.title + (group.modelData.kana ? "  ·  " + group.modelData.kana : "")
                            color: Theme.textFaint
                            font.pixelSize: 11
                            font.letterSpacing: 1
                        }
                        Rectangle { visible: side.collapsed && group.modelData.key !== "pages"; Layout.fillWidth: true; Layout.margins: 8; height: 1; color: Theme.line }
                        Repeater {
                            model: PageRegistry.pages.filter(p => p.group === group.modelData.key)
                            delegate: NavItem {
                                required property var modelData
                                Layout.fillWidth: true
                                pageId: modelData.id
                                text: modelData.title
                                value: side.valueOf(modelData.id)
                                level: side.levelOf(modelData.id)
                                spark: side.sparks[modelData.id] ?? null
                                selected: side.current === modelData.id
                                onClicked: side.picked(modelData.id)
                            }
                        }
                    }
                }
            }
        }

        Rectangle { Layout.fillWidth: true; height: 1; color: Theme.line }
        Collapse { visible: side.collapsed; Layout.alignment: Qt.AlignHCenter }
        GridLayout {
            visible: !side.collapsed
            Layout.fillWidth: true
            columns: 2
            rowSpacing: 6
            readonly property var bat: (side.dev.bats || []).length ? side.dev.bats[0] : null
            Text { text: "状态"; color: Theme.textFaint; font.pixelSize: 11 }
            Row {
                Layout.alignment: Qt.AlignRight
                spacing: 6
                LevelDot { level: side.worst; anchors.verticalCenter: parent.verticalCenter }
                Text {
                    text: side.attention > 0 ? side.attention + " 项值得看一眼" : "都在正常范围"
                    color: Theme.levelRank(side.worst) >= 2 ? Theme.levelColor(side.worst) : Theme.textDim
                    font.pixelSize: 11
                }
            }
            Text { visible: parent.bat !== null; text: "电池"; color: Theme.textFaint; font.pixelSize: 11 }
            Text {
                visible: parent.bat !== null
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignRight
                text: parent.bat ? (parent.bat.energy !== undefined ? parent.bat.energy.toFixed(1) + " Wh · " : "") + parent.bat.state : ""
                color: Theme.textDim; font.pixelSize: 11; font.family: Theme.monoFamily
            }
        }
    }

    component Collapse: Item {
        implicitWidth: 28
        implicitHeight: 28
        Rectangle { anchors.fill: parent; radius: Theme.radiusSm; color: hover.hovered ? Theme.surfaceHi : "transparent" }
        Shape {
            anchors.centerIn: parent
            width: 24
            height: 24
            scale: 0.75
            ShapePath {
                strokeColor: hover.hovered ? Theme.pinkInk : Theme.textFaint; strokeWidth: 2.2; fillColor: "transparent"
                capStyle: ShapePath.RoundCap; joinStyle: ShapePath.RoundJoin
                PathSvg { path: Theme.icon.sidebar }
            }
        }
        HoverHandler { id: hover; cursorShape: Qt.PointingHandCursor }
        TapHandler { onTapped: side.toggle() }
    }

    // TOC-line entry: a short line that grows and turns pink when selected, then the live value and status dot;
    // in the rail the title shortens to two characters over the value
    component NavItem: Item {
        id: item
        property string pageId
        property string text
        property string value
        property string level
        property var spark
        property bool selected
        signal clicked()
        implicitHeight: side.collapsed ? 46 : 33
        Rectangle {
            id: tick
            anchors.verticalCenter: parent.verticalCenter
            width: side.collapsed ? 3 : item.selected ? 30 : 10
            height: side.collapsed ? (item.selected ? 26 : 0) : 2
            radius: 1
            color: item.selected ? Theme.pink : Theme.textFaint
            Behavior on width { NumberAnimation { duration: Theme.durMed; easing.type: Easing.OutCubic } }
        }
        RowLayout {
            visible: !side.collapsed
            anchors { left: tick.right; leftMargin: 10; right: parent.right; rightMargin: 4; verticalCenter: parent.verticalCenter }
            spacing: 8
            Text {
                text: item.text
                color: item.selected || hover.hovered ? Theme.text : Theme.textDim
                font.pixelSize: 14
                font.bold: item.selected
                Layout.fillWidth: true
                elide: Text.ElideRight
            }
            Chart {
                visible: item.spark !== null
                Layout.preferredWidth: 40
                Layout.preferredHeight: 14
                points: 30
                showGrid: false
                lineWidth: 1.25
                max: item.spark ? item.spark.max : 100
                axes: false
                lines: item.spark ? [{ key: item.spark.key, name: item.text, series: item.spark.series, main: true }] : []
            }
            Text {
                text: item.value
                color: Theme.levelRank(item.level) >= 2 ? Theme.levelColor(item.level) : item.selected ? Theme.pinkInk : Theme.textFaint
                font.family: Theme.monoFamily
                font.pixelSize: 11
                horizontalAlignment: Text.AlignRight
                Layout.preferredWidth: Math.min(implicitWidth, 70)
                elide: Text.ElideLeft
            }
            LevelDot { visible: item.level !== ""; level: item.level || "normal"; implicitWidth: 6; implicitHeight: 6 }
            Item { visible: item.level === ""; implicitWidth: 6 }
        }
        Column {
            visible: side.collapsed
            anchors { left: tick.right; right: parent.right; verticalCenter: parent.verticalCenter }
            spacing: 2
            Row {
                anchors.horizontalCenter: parent.horizontalCenter
                spacing: 5
                LevelDot { visible: item.level !== ""; level: item.level || "normal"; width: 6; height: 6; anchors.verticalCenter: parent.verticalCenter }
                Text { text: item.text.slice(0, 2); color: item.selected || hover.hovered ? Theme.text : Theme.textDim; font.pixelSize: 13; font.bold: item.selected }
            }
            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                width: parent.width - 4
                horizontalAlignment: Text.AlignHCenter
                text: item.value
                visible: item.value !== ""
                color: Theme.levelRank(item.level) >= 2 ? Theme.levelColor(item.level) : Theme.textFaint
                font.family: Theme.monoFamily
                font.pixelSize: 10
                elide: Text.ElideRight
            }
        }
        HoverHandler { id: hover; cursorShape: Qt.PointingHandCursor }
        TapHandler { onTapped: item.clicked() }
    }
}
