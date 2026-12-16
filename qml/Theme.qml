// Colours, sizes and fonts; follows the system light/dark scheme unless `mode` says otherwise
pragma Singleton
import QtQuick
import HXTop

QtObject {
    id: t
    // "system", "light" or "dark"
    property string mode: AppInfo.demo("theme") || "system"
    readonly property bool dark: mode === "dark" || (mode === "system" && Qt.styleHints.colorScheme !== Qt.ColorScheme.Light)

    function pick(d, l) { return dark ? d : l }
    // one colour per mood tint and kind, for chips and accents
    function safetyColor(s) { return s === "safe" ? good : s === "keep" ? danger : s === "caution" ? warn : textFaint }
    function bytes(b) {
        const units = ["B", "KB", "MB", "GB", "TB"]
        let v = Math.max(0, b), i = 0
        while (v >= 1024 && i < 4) { v /= 1024; ++i }
        return i === 0 ? Math.round(v) + " B" : (v < 10 ? v.toFixed(1) : Math.round(v)) + " " + units[i]
    }
    function rate(b) { return bytes(b) + "/s" }
    // "1 时 05 分", "38 分"
    function hoursMin(h) { const m = Math.round(h * 60); return m >= 60 ? Math.floor(m / 60) + " 时 " + String(m % 60).padStart(2, "0") + " 分" : m + " 分" }

    // surfaces, back to front
    readonly property color window: pick("#141218", "#f4eee9")
    readonly property color dots: pick("#25212b", "#e4d9d2")
    readonly property color sheet: pick("#1b1820", "#fffcfa")
    readonly property color surface: pick("#221e27", "#ffffff")
    readonly property color surfaceHi: pick("#2b2631", "#f7eff4")
    readonly property color line: pick("#342e3b", "#eadfe5")
    readonly property color text: pick("#f4eff6", "#2a2230")
    readonly property color textDim: pick("#b9afc1", "#64596b")
    readonly property color textFaint: pick("#867b8f", "#9a8ea1")

    // blog and mascot palette; the *Ink variants are for text on the page background
    readonly property color pink: "#ff88ff"
    readonly property color pinkInk: pick("#ff9cff", "#c23fc2")
    readonly property color textOnPink: "#2a0f2e"
    readonly property color violet: pick("#bc8cff", "#8656d8")
    readonly property color sky: pick("#58c4ff", "#1c8ccc")
    readonly property color polka: pick("#8fb9e0", "#4d7eaf")
    readonly property color brown: pick("#cf9367", "#99603d")
    readonly property color cream: pick("#f3c775", "#b5832a")
    readonly property color good: pick("#62d095", "#2c9a5f")
    readonly property color warn: pick("#f3b25e", "#b8741f")
    readonly property color danger: pick("#ff5f7e", "#d43a57")

    // semantic levels from core/health.h, the same everywhere: value text, dots, bars, heat cells, findings.
    // Normal is quiet (plain text, a green dot); light colours are lowered to 4.5:1 on the sheet
    readonly property color levelNormal: good
    readonly property color levelElevated: pick("#f3c775", "#8f6a00")
    readonly property color levelHigh: pick("#ff9a52", "#b34a06")
    readonly property color levelCritical: danger
    readonly property var levelNames: ({ normal: "正常", elevated: "偏高", high: "高", critical: "危险" })
    function levelColor(l) { return l === "critical" ? levelCritical : l === "high" ? levelHigh : l === "elevated" ? levelElevated : levelNormal }
    function levelText(l) { return !l || l === "normal" ? text : levelColor(l) }
    function levelRank(l) { return l === "critical" ? 3 : l === "high" ? 2 : l === "elevated" ? 1 : 0 }
    function soft(c, a) { return Qt.rgba(c.r, c.g, c.b, a) }

    // one hue per device kind, used by charts, tiles and the sidebar
    readonly property var series: ({
        cpu: pink, gpu: violet, mem: sky, swap: polka, disk: brown, net: polka, bat: cream, up: violet
    })

    readonly property int radiusSm: 8
    readonly property int radius: 12
    readonly property int radiusLg: 18
    readonly property int windowRadius: 16
    readonly property string fontFamily: AppInfo.uiFont
    readonly property string monoFamily: AppInfo.monoFont
    readonly property int durFast: 120
    readonly property int durMed: 200

    // stroke icons, 24 x 24 SVG paths
    readonly property var icon: ({
        minimize: "M5 12h14",
        maximize: "M6 6h12v12H6z",
        restore: "M8 8h10v10H8z M6 16V6h10",
        close: "M6 6l12 12 M18 6L6 18",
        search: "M11 4a7 7 0 1 0 0 14a7 7 0 1 0 0-14z M16.5 16.5L21 21",
        chevronRight: "M9 6l6 6-6 6",
        chevronDown: "M6 9l6 6 6-6",
        chevronLeft: "M15 6l-6 6 6 6",
        copy: "M9 9h10v10H9z M5 15V5h10",
        folder: "M3 7h6l2 2h10v10H3z",
        info: "M12 4a8 8 0 1 0 0 16a8 8 0 1 0 0-16z M12 11v5 M12 8v.01",
        sidebar: "M4 5h16v14H4z M9 5v14"
    })
}
