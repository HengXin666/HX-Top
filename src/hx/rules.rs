//! Plain-language rule table: known commands, what they are, and whether closing them is safe

use serde::Serialize;

use super::procfs::ProcInfo;

#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize)]
#[serde(rename_all = "snake_case")]
pub enum Safety {
    /// Closing it loses nothing the user cannot restart
    Safe,
    /// Check whether you still need it first
    Caution,
    /// Part of the desktop or an app in use; leave it
    Keep,
}

impl Safety {
    pub fn label(self) -> &'static str {
        match self {
            Safety::Safe => "可以关",
            Safety::Caution => "确认后再关",
            Safety::Keep => "别关",
        }
    }
}

#[derive(Debug, Serialize)]
pub struct Rule {
    pub id: &'static str,
    /// Executable names (argv[0] basename or comm); a trailing * matches a prefix; empty matches any
    #[serde(skip)]
    names: &'static [&'static str],
    /// The command line must contain one of these; empty needs none
    #[serde(skip)]
    args: &'static [&'static str],
    pub title: &'static str,
    pub what: &'static str,
    pub safety: Safety,
    pub advice: &'static str,
}

const NODE: &[&str] = &["node", "bun", "deno", "npm", "pnpm", "npx", "yarn"];
const CHROME: &[&str] = &[
    "chrome",
    "chromium",
    "headless_shell",
    "chrome-headless-shell",
    "chrome_crashpad_handler",
];
const FIREFOX_CHILDREN: &[&str] = &[
    "Isolated Web Co",
    "Web Content",
    "WebExtensions",
    "Isolated Servic",
    "Privileged Cont",
    "RDD Process",
    "Socket Process",
    "Utility Process",
    "forkserver",
];

/// Ordered; the first match wins, so specific rules come before generic ones
#[rustfmt::skip]
pub static RULES: &[Rule] = &[
    Rule { id: "vite", names: NODE, args: &["vite"], title: "Vite 开发服务器", what: "前端项目在开发时起的本地网页服务, 改代码会自动刷新页面", safety: Safety::Safe, advice: "没人在看这个页面就可以关, 需要时在项目里重新 npm run dev" },
    Rule { id: "docusaurus", names: NODE, args: &["docusaurus"], title: "Docusaurus 文档站开发服务器", what: "文档网站的本地预览服务, 很吃内存", safety: Safety::Safe, advice: "预览完就可以关; 同一个仓库开了两个以上肯定有多余的" },
    Rule { id: "next-dev", names: NODE, args: &["next dev", "next-server", "next/dist"], title: "Next.js 开发服务器", what: "Next.js 网站的本地开发服务", safety: Safety::Safe, advice: "不在开发这个网站就可以关" },
    Rule { id: "webpack-dev", names: NODE, args: &["webpack serve", "webpack-dev-server", "react-scripts start"], title: "Webpack 开发服务器", what: "前端项目的本地开发服务", safety: Safety::Safe, advice: "不在开发这个项目就可以关" },
    Rule { id: "esbuild", names: &["esbuild"], args: &[], title: "esbuild 打包进程", what: "Vite 等工具带起来的打包子进程", safety: Safety::Safe, advice: "跟着它的开发服务器一起关" },
    Rule { id: "tsserver", names: NODE, args: &["tsserver", "typescript-language-server"], title: "TypeScript 语言服务", what: "编辑器用来做代码补全和报错检查的后台服务", safety: Safety::Caution, advice: "编辑器还开着这个项目就留着, 关了编辑器会自己重启它" },
    Rule { id: "gradle-daemon", names: &["java"], args: &["GradleDaemon", "gradle-launcher"], title: "Gradle 守护进程", what: "Android/Java 构建工具留在后台的常驻进程, 为了下次构建更快", safety: Safety::Safe, advice: "不在构建就可以关, 下次构建会自动重新启动; 两个 Java 版本会各留一个" },
    Rule { id: "kotlin-daemon", names: &["java"], args: &["KotlinCompileDaemon", "kotlin-daemon"], title: "Kotlin 编译守护进程", what: "Kotlin 编译器留在后台的常驻进程", safety: Safety::Safe, advice: "不在编译就可以关, 下次编译会自动重启" },
    Rule { id: "playwright", names: CHROME, args: &["ms-playwright", "playwright"], title: "Playwright 无头浏览器", what: "自动化测试或 Agent 截图用的后台浏览器, 没有窗口", safety: Safety::Safe, advice: "测试或截图跑完后还留着就是漏关的, 可以关" },
    Rule { id: "headless-chrome", names: CHROME, args: &["--headless"], title: "无头浏览器", what: "脚本控制的后台浏览器, 没有窗口", safety: Safety::Safe, advice: "没有脚本在用就可以关" },
    Rule { id: "mihomo", names: &["mihomo", "verge-mihomo", "clash", "clash-meta", "clash-verge-service"], args: &[], title: "mihomo 代理核心", what: "Clash Verge 的代理内核, 全部网络流量都从它过", safety: Safety::Keep, advice: "关了会断网; 长期占满一核多半是规则或订阅太大, 可在 Clash Verge 里精简规则或关掉嗅探" },
    Rule { id: "clash-verge", names: &["clash-verge", "verge"], args: &[], title: "Clash Verge 界面", what: "代理软件的图形界面", safety: Safety::Caution, advice: "关掉界面通常不影响代理内核" },
    Rule { id: "qemu", names: &["qemu-system-*", "qemu-kvm"], args: &[], title: "QEMU 虚拟机", what: "一台正在运行的虚拟机, 内存按虚拟机配置整块占用", safety: Safety::Caution, advice: "先在虚拟机里关机, 直接结束相当于拔电源" },
    Rule { id: "libvirt", names: &["libvirtd", "virtqemud", "virtlogd", "virtnetworkd"], args: &[], title: "libvirt 虚拟化服务", what: "管理虚拟机的系统服务", safety: Safety::Keep, advice: "不用虚拟机可以在系统服务里停用, 不要直接结束" },
    Rule { id: "firefox-child", names: FIREFOX_CHILDREN, args: &[], title: "Firefox 子进程", what: "Firefox 每个标签页或扩展单独的进程", safety: Safety::Caution, advice: "结束会让对应标签页崩溃; 想省内存就关掉不用的标签页" },
    Rule { id: "firefox", names: &["firefox", "firefox-bin", "firefox-esr"], args: &[], title: "Firefox 浏览器", what: "浏览器主进程", safety: Safety::Keep, advice: "在浏览器里关闭" },
    Rule { id: "vscode", names: &["code", "code-oss", "codium", "cursor", "electron"], args: &[], title: "VS Code 组件", what: "VS Code (或 Cursor) 的窗口, 插件宿主或辅助进程", safety: Safety::Caution, advice: "在编辑器里关窗口; 插件宿主吃资源可以在命令面板里重启扩展宿主" },
    Rule { id: "rust-analyzer", names: &["rust-analyzer"], args: &[], title: "Rust 语言服务", what: "编辑器做 Rust 代码补全和检查的服务", safety: Safety::Caution, advice: "编辑器还开着就留着" },
    Rule { id: "uvicorn", names: &["python*", "uvicorn"], args: &["uvicorn"], title: "Python 网页服务 (uvicorn)", what: "Python 后端项目的本地服务", safety: Safety::Safe, advice: "不在开发这个后端就可以关" },
    Rule { id: "python", names: &["python*"], args: &[], title: "Python 脚本", what: "一个正在运行的 Python 程序, 可能是脚本, 批处理任务或服务", safety: Safety::Caution, advice: "看命令行确认是什么任务; 批量渲染一类任务跑完前别关" },
    Rule { id: "codex", names: &["codex"], args: &[], title: "Codex Agent", what: "OpenAI Codex 命令行 Agent 本体", safety: Safety::Keep, advice: "关了会中断它正在做的任务; 它留下的开发服务器可以单独关" },
    Rule { id: "claude", names: &["claude"], args: &[], title: "Claude Code Agent", what: "Claude Code 命令行 Agent 本体", safety: Safety::Keep, advice: "关了会中断它正在做的任务; 它留下的开发服务器可以单独关" },
    Rule { id: "hxoad", names: &["hxoad"], args: &[], title: "hxoa 守护进程", what: "远程 Agent 在本机执行命令的通道", safety: Safety::Keep, advice: "关了远程 Agent 就连不上本机" },
    Rule { id: "node", names: NODE, args: &[], title: "Node.js 程序", what: "一个 JavaScript 程序, 常见是开发服务器, 构建脚本或命令行工具", safety: Safety::Caution, advice: "看命令行和来源确认是什么, 没人在用就可以关" },
    Rule { id: "java", names: &["java"], args: &[], title: "Java 程序", what: "一个 Java 程序", safety: Safety::Caution, advice: "看命令行确认是什么" },
    Rule { id: "shell", names: &["bash", "zsh", "fish", "sh", "dash"], args: &[], title: "命令行 shell", what: "终端里的命令解释器", safety: Safety::Keep, advice: "在终端里退出, 别直接结束" },
    Rule { id: "desktop", names: &["plasmashell", "kwin_wayland", "kwin_x11", "Xwayland", "pipewire", "pipewire-pulse", "wireplumber", "systemd", "dbus-daemon", "dbus-broker", "kded6", "ksmserver", "polkitd", "sddm"], args: &[], title: "桌面系统组件", what: "桌面, 声音或系统服务的一部分", safety: Safety::Keep, advice: "别关, 会让桌面或声音出问题" },
    Rule { id: "docker", names: &["dockerd", "containerd", "containerd-shim-runc-v2", "podman"], args: &[], title: "容器服务", what: "Docker 或 Podman 的后台服务", safety: Safety::Keep, advice: "用 docker 命令停容器, 不要直接结束服务" },
];

fn name_matches(pattern: &str, name: &str) -> bool {
    match pattern.strip_suffix('*') {
        Some(prefix) => name.starts_with(prefix),
        None => pattern == name,
    }
}

pub fn match_rule(p: &ProcInfo) -> Option<&'static Rule> {
    let exe = p.exe_name();
    let cmd = p.cmdline.join(" ");
    RULES.iter().find(|r| {
        (r.names.is_empty()
            || r.names
                .iter()
                .any(|n| name_matches(n, exe) || name_matches(n, &p.comm)))
            && (r.args.is_empty() || r.args.iter().any(|a| cmd.contains(a)))
    })
}

#[cfg(test)]
mod tests {
    use super::*;

    fn proc(comm: &str, cmd: &[&str]) -> ProcInfo {
        ProcInfo {
            pid: 1,
            ppid: 0,
            uid: 0,
            comm: comm.into(),
            cmdline: cmd.iter().map(|s| s.to_string()).collect(),
            cwd: None,
            cgroup: String::new(),
            state: 'S',
            rss_bytes: 0,
            swap_bytes: 0,
            cpu_ticks: 0,
            start_ticks: 0,
        }
    }

    fn id(comm: &str, cmd: &[&str]) -> Option<&'static str> {
        match_rule(&proc(comm, cmd)).map(|r| r.id)
    }

    #[test]
    fn known_commands_map_to_specific_rules() {
        assert_eq!(
            id(
                "node",
                &["node", "/x/node_modules/.bin/vite", "--port", "5173"]
            ),
            Some("vite")
        );
        assert_eq!(
            id(
                "node",
                &["node", "/x/node_modules/.bin/docusaurus", "start"]
            ),
            Some("docusaurus")
        );
        assert_eq!(
            id(
                "java",
                &[
                    "/usr/lib/jvm/java-21/bin/java",
                    "org.gradle.launcher.daemon.bootstrap.GradleDaemon",
                    "8.7"
                ]
            ),
            Some("gradle-daemon")
        );
        assert_eq!(
            id(
                "java",
                &["java", "org.jetbrains.kotlin.daemon.KotlinCompileDaemon"]
            ),
            Some("kotlin-daemon")
        );
        assert_eq!(
            id(
                "headless_shell",
                &[
                    "/home/u/.cache/ms-playwright/chromium-1/headless_shell",
                    "--headless"
                ]
            ),
            Some("playwright")
        );
        assert_eq!(
            id("verge-mihomo", &["/usr/bin/verge-mihomo", "-d", "/x"]),
            Some("mihomo")
        );
        assert_eq!(
            id("qemu-system-x86", &["qemu-system-x86_64", "-m", "8G"]),
            Some("qemu")
        );
        assert_eq!(
            id(
                "Isolated Web Co",
                &["/usr/lib/firefox/firefox", "-contentproc"]
            ),
            Some("firefox-child")
        );
        assert_eq!(
            id("python3", &["python3", "-m", "uvicorn", "app:app"]),
            Some("uvicorn")
        );
        assert_eq!(id("node", &["node", "server.js"]), Some("node"));
        assert_eq!(id("mystery", &["mystery"]), None);
    }
}
