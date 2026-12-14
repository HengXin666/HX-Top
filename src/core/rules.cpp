#include "core/rules.h"

#include <algorithm>

namespace hx::rules {
namespace {

constexpr std::string_view kNode[] = {"node", "bun", "deno", "npm", "pnpm", "npx", "yarn"};
constexpr std::string_view kChrome[] = {"chrome", "chromium", "headless_shell", "chrome-headless-shell", "chrome_crashpad_handler"};
constexpr std::string_view kFirefoxChildren[] = {"Isolated Web Co", "Web Content", "WebExtensions", "Isolated Servic", "Privileged Cont", "RDD Process", "Socket Process", "Utility Process", "forkserver"};
constexpr std::string_view kA_vite[] = {"vite"};
constexpr std::string_view kA_docusaurus[] = {"docusaurus"};
constexpr std::string_view kA_next_dev[] = {"next dev", "next-server", "next/dist"};
constexpr std::string_view kA_webpack_dev[] = {"webpack serve", "webpack-dev-server", "react-scripts start"};
constexpr std::string_view kN_esbuild[] = {"esbuild"};
constexpr std::string_view kA_tsserver[] = {"tsserver", "typescript-language-server"};
constexpr std::string_view kN_gradle_daemon[] = {"java"};
constexpr std::string_view kA_gradle_daemon[] = {"GradleDaemon", "gradle-launcher"};
constexpr std::string_view kN_kotlin_daemon[] = {"java"};
constexpr std::string_view kA_kotlin_daemon[] = {"KotlinCompileDaemon", "kotlin-daemon"};
constexpr std::string_view kA_playwright[] = {"ms-playwright", "playwright"};
constexpr std::string_view kA_headless_chrome[] = {"--headless"};
constexpr std::string_view kN_mihomo[] = {"mihomo", "verge-mihomo", "clash", "clash-meta", "clash-verge-service"};
constexpr std::string_view kN_clash_verge[] = {"clash-verge", "verge"};
constexpr std::string_view kN_qemu[] = {"qemu-system-*", "qemu-kvm"};
constexpr std::string_view kN_libvirt[] = {"libvirtd", "virtqemud", "virtlogd", "virtnetworkd"};
constexpr std::string_view kN_firefox[] = {"firefox", "firefox-bin", "firefox-esr"};
constexpr std::string_view kN_vscode[] = {"code", "code-oss", "codium", "cursor", "electron"};
constexpr std::string_view kN_rust_analyzer[] = {"rust-analyzer"};
constexpr std::string_view kN_uvicorn[] = {"python*", "uvicorn"};
constexpr std::string_view kA_uvicorn[] = {"uvicorn"};
constexpr std::string_view kN_python[] = {"python*"};
constexpr std::string_view kN_codex[] = {"codex"};
constexpr std::string_view kN_claude[] = {"claude"};
constexpr std::string_view kN_hxoad[] = {"hxoad"};
constexpr std::string_view kN_java[] = {"java"};
constexpr std::string_view kN_shell[] = {"bash", "zsh", "fish", "sh", "dash"};
constexpr std::string_view kN_desktop[] = {"plasmashell", "kwin_wayland", "kwin_x11", "Xwayland", "pipewire", "pipewire-pulse", "wireplumber", "systemd", "dbus-daemon", "dbus-broker", "kded6", "ksmserver", "polkitd", "sddm"};
constexpr std::string_view kN_docker[] = {"dockerd", "containerd", "containerd-shim-runc-v2", "podman"};

// Ordered; the first match wins, so specific rules come before generic ones
const Rule kRules[] = {
    {"vite", kNode, kA_vite, "Vite 开发服务器", "前端项目在开发时起的本地网页服务, 改代码会自动刷新页面", Safety::Safe, "没人在看这个页面就可以关, 需要时在项目里重新 npm run dev"},
    {"docusaurus", kNode, kA_docusaurus, "Docusaurus 文档站开发服务器", "文档网站的本地预览服务, 很吃内存", Safety::Safe, "预览完就可以关; 同一个仓库开了两个以上肯定有多余的"},
    {"next-dev", kNode, kA_next_dev, "Next.js 开发服务器", "Next.js 网站的本地开发服务", Safety::Safe, "不在开发这个网站就可以关"},
    {"webpack-dev", kNode, kA_webpack_dev, "Webpack 开发服务器", "前端项目的本地开发服务", Safety::Safe, "不在开发这个项目就可以关"},
    {"esbuild", kN_esbuild, {}, "esbuild 打包进程", "Vite 等工具带起来的打包子进程", Safety::Safe, "跟着它的开发服务器一起关"},
    {"tsserver", kNode, kA_tsserver, "TypeScript 语言服务", "编辑器用来做代码补全和报错检查的后台服务", Safety::Caution, "编辑器还开着这个项目就留着, 关了编辑器会自己重启它"},
    {"gradle-daemon", kN_gradle_daemon, kA_gradle_daemon, "Gradle 守护进程", "Android/Java 构建工具留在后台的常驻进程, 为了下次构建更快", Safety::Safe, "不在构建就可以关, 下次构建会自动重新启动; 两个 Java 版本会各留一个"},
    {"kotlin-daemon", kN_kotlin_daemon, kA_kotlin_daemon, "Kotlin 编译守护进程", "Kotlin 编译器留在后台的常驻进程", Safety::Safe, "不在编译就可以关, 下次编译会自动重启"},
    {"playwright", kChrome, kA_playwright, "Playwright 无头浏览器", "自动化测试或 Agent 截图用的后台浏览器, 没有窗口", Safety::Safe, "测试或截图跑完后还留着就是漏关的, 可以关"},
    {"headless-chrome", kChrome, kA_headless_chrome, "无头浏览器", "脚本控制的后台浏览器, 没有窗口", Safety::Safe, "没有脚本在用就可以关"},
    {"mihomo", kN_mihomo, {}, "mihomo 代理核心", "Clash Verge 的代理内核, 全部网络流量都从它过", Safety::Keep, "关了会断网; 长期占满一核多半是规则或订阅太大, 可在 Clash Verge 里精简规则或关掉嗅探"},
    {"clash-verge", kN_clash_verge, {}, "Clash Verge 界面", "代理软件的图形界面", Safety::Caution, "关掉界面通常不影响代理内核"},
    {"qemu", kN_qemu, {}, "QEMU 虚拟机", "一台正在运行的虚拟机, 内存按虚拟机配置整块占用", Safety::Caution, "先在虚拟机里关机, 直接结束相当于拔电源"},
    {"libvirt", kN_libvirt, {}, "libvirt 虚拟化服务", "管理虚拟机的系统服务", Safety::Keep, "不用虚拟机可以在系统服务里停用, 不要直接结束"},
    {"firefox-child", kFirefoxChildren, {}, "Firefox 子进程", "Firefox 每个标签页或扩展单独的进程", Safety::Caution, "结束会让对应标签页崩溃; 想省内存就关掉不用的标签页"},
    {"firefox", kN_firefox, {}, "Firefox 浏览器", "浏览器主进程", Safety::Keep, "在浏览器里关闭"},
    {"vscode", kN_vscode, {}, "VS Code 组件", "VS Code (或 Cursor) 的窗口, 插件宿主或辅助进程", Safety::Caution, "在编辑器里关窗口; 插件宿主吃资源可以在命令面板里重启扩展宿主"},
    {"rust-analyzer", kN_rust_analyzer, {}, "Rust 语言服务", "编辑器做 Rust 代码补全和检查的服务", Safety::Caution, "编辑器还开着就留着"},
    {"uvicorn", kN_uvicorn, kA_uvicorn, "Python 网页服务 (uvicorn)", "Python 后端项目的本地服务", Safety::Safe, "不在开发这个后端就可以关"},
    {"python", kN_python, {}, "Python 脚本", "一个正在运行的 Python 程序, 可能是脚本, 批处理任务或服务", Safety::Caution, "看命令行确认是什么任务; 批量渲染一类任务跑完前别关"},
    {"codex", kN_codex, {}, "Codex Agent", "OpenAI Codex 命令行 Agent 本体", Safety::Keep, "关了会中断它正在做的任务; 它留下的开发服务器可以单独关"},
    {"claude", kN_claude, {}, "Claude Code Agent", "Claude Code 命令行 Agent 本体", Safety::Keep, "关了会中断它正在做的任务; 它留下的开发服务器可以单独关"},
    {"hxoad", kN_hxoad, {}, "hxoa 守护进程", "远程 Agent 在本机执行命令的通道", Safety::Keep, "关了远程 Agent 就连不上本机"},
    {"node", kNode, {}, "Node.js 程序", "一个 JavaScript 程序, 常见是开发服务器, 构建脚本或命令行工具", Safety::Caution, "看命令行和来源确认是什么, 没人在用就可以关"},
    {"java", kN_java, {}, "Java 程序", "一个 Java 程序", Safety::Caution, "看命令行确认是什么"},
    {"shell", kN_shell, {}, "命令行 shell", "终端里的命令解释器", Safety::Keep, "在终端里退出, 别直接结束"},
    {"desktop", kN_desktop, {}, "桌面系统组件", "桌面, 声音或系统服务的一部分", Safety::Keep, "别关, 会让桌面或声音出问题"},
    {"docker", kN_docker, {}, "容器服务", "Docker 或 Podman 的后台服务", Safety::Keep, "用 docker 命令停容器, 不要直接结束服务"},
};

bool nameMatches(std::string_view pattern, std::string_view name) {
    if (!pattern.empty() && pattern.back() == '*')
        return name.substr(0, pattern.size() - 1) == pattern.substr(0, pattern.size() - 1);
    return pattern == name;
}

} // namespace

std::string_view label(Safety s) {
    switch (s) {
    case Safety::Safe: return "可以关";
    case Safety::Caution: return "确认后再关";
    case Safety::Keep: return "别关";
    }
    return {};
}

std::string_view key(Safety s) {
    switch (s) {
    case Safety::Safe: return "safe";
    case Safety::Caution: return "caution";
    case Safety::Keep: return "keep";
    }
    return {};
}

std::span<const Rule> all() { return kRules; }

const Rule *match(const procfs::ProcInfo &p) {
    auto exe = p.exeName();
    auto cmd = p.joinedCmdline();
    for (const auto &r : kRules) {
        bool nameOk = r.names.empty() || std::any_of(r.names.begin(), r.names.end(), [&](std::string_view n) {
                          return nameMatches(n, exe) || nameMatches(n, p.comm);
                      });
        bool argOk = r.args.empty() || std::any_of(r.args.begin(), r.args.end(), [&](std::string_view a) {
                         return cmd.find(a) != std::string::npos;
                     });
        if (nameOk && argOk)
            return &r;
    }
    return nullptr;
}

} // namespace hx::rules
