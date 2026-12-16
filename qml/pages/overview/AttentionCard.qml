// 需要留意: the mascot with a headline, device findings (what, why, where it is explained), then process problems
import QtQuick
import QtQuick.Layouts
import HXTop

Card {
    id: card
    property var dev: ({})
    property var sum: ({})
    readonly property var findings: dev.findings || []
    readonly property int problems: Hx.hasAnalysis ? (sum.problemCount || 0) : 0
    readonly property int total: findings.length + problems
    readonly property string worst: findings.length ? findings[0].level : problems ? "elevated" : "normal"
    implicitHeight: col.implicitHeight + 28

    readonly property string headline: {
        if (!Hx.hasAnalysis) return "正在看一眼…"
        if (total === 0) return "都挺好, 没有要处理的"
        return "有 <font color=\"" + Theme.levelColor(worst) + "\">" + total + "</font> 项值得看一眼"
    }
    readonly property string detail: {
        if (!Hx.hasAnalysis) return ""
        const parts = []
        if (findings.length) parts.push(findings.length + " 项来自设备, 点一行去看它的页面")
        if ((sum.endableCount || 0) > 0) parts.push(sum.endableCount + " 个进程可以直接关, 能腾出 " + Theme.bytes(sum.endableBytes))
        else if (total === 0) parts.push(sum.procCount + " 个进程, 温度, 内存和磁盘都在正常范围")
        if (Hx.moodWhy) parts.push(Hx.moodWhy)
        return parts.join("; ")
    }

    ColumnLayout {
        id: col
        anchors { left: parent.left; right: parent.right; top: parent.top; margins: 14 }
        spacing: 2
        RowLayout {
            Layout.fillWidth: true
            spacing: 14
            Mascot { mood: Hx.mood; Layout.preferredWidth: 72; Layout.preferredHeight: 72 }
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 3
                Text { text: "いまのようす · 需要留意"; color: Theme.textFaint; font.pixelSize: 11 }
                Text { text: card.headline; textFormat: Text.StyledText; color: Theme.text; font.pixelSize: 20; font.bold: true; elide: Text.ElideRight; Layout.fillWidth: true }
                Text { text: card.detail; color: Theme.textDim; font.pixelSize: 12; elide: Text.ElideRight; Layout.fillWidth: true }
            }
            HxButton {
                kind: "primary"
                visible: (card.sum.endableCount || 0) > 0
                text: "结束可以关的 " + card.sum.endableCount + " 项"
                onClicked: Dialogs.confirmEnd(card.sum.endablePids, "结束可以关的 " + card.sum.endableCount + " 项?")
            }
            HxButton { text: "问题清单"; onClicked: Dialogs.go("problems") }
        }
        GridLayout {
            visible: card.total > 0
            Layout.fillWidth: true
            Layout.topMargin: 6
            columns: card.width > 900 ? 2 : 1
            columnSpacing: 14
            rowSpacing: 0
            Repeater {
                model: Math.min(card.findings.length, 4)
                delegate: AttentionRow {
                    required property int index
                    readonly property var finding: card.findings[index] || ({})
                    Layout.fillWidth: true
                    Layout.preferredWidth: 1
                    level: finding.level
                    title: finding.title
                    why: finding.why
                    targetTitle: (PageRegistry.find(finding.page) || {}).title || ""
                    onOpen: Dialogs.go(finding.page)
                }
            }
            // process problems fill the rest of four rows; the sheet says why and offers the actions
            Repeater {
                model: Hx.problemRows
                delegate: AttentionRow {
                    required property var row
                    required property int index
                    visible: index < Math.max(0, 4 - card.findings.length)
                    Layout.fillWidth: true
                    Layout.preferredWidth: 1
                    level: row.kind === "crashes" || row.kind === "sustained_cpu" ? "high" : "elevated"
                    title: row.name + (row.count > 1 ? " ×" + row.count : "") + " · " + row.kindLabel
                    why: row.summary
                    targetTitle: row.endable ? "可以关" : "看看"
                    onOpen: Dialogs.problem(row.key)
                }
            }
        }
        Text {
            readonly property int shownProblems: Math.min(card.problems, Math.max(0, 4 - card.findings.length))
            visible: card.problems > shownProblems
            text: "还有 " + (card.problems - shownProblems) + " 个进程问题 · 全部 →"
            color: Theme.pinkInk
            font.pixelSize: 12
            font.bold: true
            Layout.topMargin: 4
            HoverHandler { cursorShape: Qt.PointingHandCursor }
            TapHandler { onTapped: Dialogs.go("problems") }
        }
    }
}
