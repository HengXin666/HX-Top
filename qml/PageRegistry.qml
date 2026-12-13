// Every page the sidebar lists, in order. A page is a file under qml/pages (listed in CMakeLists.txt QML_FILES)
// plus one entry here: id (stable, used for navigation), title, kana and en (the small header line),
// group ("pages" or "devices") and file. `badge` names a key in Main.badges that a service fills.
pragma Singleton
import QtQuick

QtObject {
    readonly property var groups: [
        { key: "pages", title: "页面", kana: "" },
        { key: "devices", title: "设备", kana: "デバイス" }
    ]

    readonly property var pages: [
        { id: "overview", title: "总览", en: "OVERVIEW", kana: "そうらん", group: "pages", file: "pages/PlaceholderPage.qml", badge: "" },
        { id: "problems", title: "问题清单", en: "PROBLEMS", kana: "もんだい", group: "pages", file: "pages/PlaceholderPage.qml", badge: "problems" },
        { id: "origins", title: "来源", en: "ORIGINS", kana: "でどころ", group: "pages", file: "pages/PlaceholderPage.qml", badge: "origins" },
        { id: "processes", title: "进程", en: "PROCESSES", kana: "プロセス", group: "pages", file: "pages/PlaceholderPage.qml", badge: "processes" },
        { id: "apps", title: "应用", en: "APPS", kana: "アプリ", group: "pages", file: "pages/PlaceholderPage.qml", badge: "" },
        { id: "storage", title: "存储", en: "STORAGE", kana: "ストレージ", group: "pages", file: "pages/PlaceholderPage.qml", badge: "storage" },
        { id: "cpu", title: "处理器", en: "CPU", kana: "プロセッサ", group: "devices", file: "pages/PlaceholderPage.qml", badge: "cpu" },
        { id: "memory", title: "内存", en: "MEMORY", kana: "メモリ", group: "devices", file: "pages/PlaceholderPage.qml", badge: "memory" },
        { id: "gpu", title: "显卡", en: "GPU", kana: "グラフィックス", group: "devices", file: "pages/PlaceholderPage.qml", badge: "gpu" },
        { id: "disk", title: "磁盘", en: "DISKS", kana: "ディスク", group: "devices", file: "pages/PlaceholderPage.qml", badge: "disk" },
        { id: "network", title: "网络", en: "NETWORK", kana: "ネットワーク", group: "devices", file: "pages/PlaceholderPage.qml", badge: "network" },
        { id: "battery", title: "电池", en: "BATTERY", kana: "バッテリー", group: "devices", file: "pages/PlaceholderPage.qml", badge: "battery" }
    ]

    function find(id) {
        for (let i = 0; i < pages.length; ++i)
            if (pages[i].id === id)
                return pages[i]
        return pages[0]
    }
}
