//! What can be cleaned: a table of rules in plain Chinese; suggest.rs matches them

use serde::Serialize;

#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize)]
#[serde(rename_all = "lowercase")]
pub enum Risk {
    Low,
    Mid,
    High,
}

impl Risk {
    pub fn label(self) -> &'static str {
        match self {
            Risk::Low => "低风险",
            Risk::Mid => "中风险",
            Risk::High => "高风险",
        }
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum Group {
    /// Keep the newest `keep` entries of each name with its trailing -<version> removed
    ByStem,
    All,
}

#[derive(Debug, Clone, Copy)]
pub enum Target {
    /// A path under $HOME
    Home(&'static str),
    /// A path outside $HOME, shown for information only
    Abs(&'static str),
    /// Old entries of a versioned directory under $HOME, keeping the newest `keep` per group
    OldVersions {
        dir: &'static str,
        group: Group,
        keep: usize,
    },
    /// A build output directory found by the scan, next to one of `marker`
    Artifact {
        name: &'static str,
        marker: &'static [&'static str],
        need_git: bool,
    },
    /// A git worktree inside one of these directories (or the directory itself), clean and merged
    Worktree { parent: &'static str },
}

pub struct Rule {
    pub id: &'static str,
    pub title: &'static str,
    pub what: &'static str,
    pub risk: Risk,
    pub regenerable: bool,
    /// May be deleted for good when the user asks for it explicitly
    pub permanent_ok: bool,
    /// Can go to the trash; false for the trash itself
    pub trash_ok: bool,
    pub info_only: bool,
    /// Untouched for at least this long
    pub min_age_days: u64,
    pub target: Target,
}

const fn cache(
    id: &'static str,
    title: &'static str,
    what: &'static str,
    path: &'static str,
) -> Rule {
    Rule {
        id,
        title,
        what,
        risk: Risk::Low,
        regenerable: true,
        permanent_ok: true,
        trash_ok: true,
        info_only: false,
        min_age_days: 0,
        target: Target::Home(path),
    }
}

const fn info(id: &'static str, title: &'static str, what: &'static str, target: Target) -> Rule {
    Rule {
        id,
        title,
        what,
        risk: Risk::High,
        regenerable: false,
        permanent_ok: false,
        trash_ok: false,
        info_only: true,
        min_age_days: 0,
        target,
    }
}

const fn artifact(
    id: &'static str,
    title: &'static str,
    what: &'static str,
    name: &'static str,
    marker: &'static [&'static str],
    days: u64,
) -> Rule {
    Rule {
        id,
        title,
        what,
        risk: Risk::Low,
        regenerable: true,
        permanent_ok: true,
        trash_ok: true,
        info_only: false,
        min_age_days: days,
        target: Target::Artifact {
            name,
            marker,
            need_git: true,
        },
    }
}

const fn worktree(id: &'static str, parent: &'static str) -> Rule {
    Rule {
        id,
        title: "Agent 留下的工作树",
        what: "Agent 开的临时 git 工作树, 没有未提交的改动, 分支也已合进主线; 删掉后在主仓库跑 git worktree prune 清掉登记",
        risk: Risk::Mid,
        regenerable: false,
        permanent_ok: false,
        trash_ok: true,
        info_only: false,
        min_age_days: 1,
        target: Target::Worktree { parent },
    }
}

pub static RULES: &[Rule] = &[
    cache(
        "pip",
        "pip 下载缓存",
        "pip 装过的包的安装包缓存, 删了下次安装会重新下载",
        ".cache/pip",
    ),
    cache(
        "uv",
        "uv 缓存",
        "uv 下载和解包过的 Python 包, 删了下次会重新下载",
        ".cache/uv",
    ),
    cache(
        "npm",
        "npm 缓存",
        "npm 下载过的包, 删了下次 npm install 重新下载",
        ".npm/_cacache",
    ),
    cache(
        "pnpm",
        "pnpm 包仓库",
        "pnpm 的全局包仓库, 删了各项目下次安装时重新下载",
        ".local/share/pnpm/store",
    ),
    cache(
        "yarn",
        "yarn 缓存",
        "yarn 下载过的包, 删了下次安装重新下载",
        ".cache/yarn",
    ),
    cache(
        "cargo-cache",
        "Cargo 下载的 crate 包",
        "Rust 依赖的压缩包, 删了下次编译重新下载",
        ".cargo/registry/cache",
    ),
    cache(
        "cargo-src",
        "Cargo 解开的 crate 源码",
        "由上面的压缩包解开, 删了下次编译重新解开或下载",
        ".cargo/registry/src",
    ),
    cache(
        "go-build",
        "Go 编译缓存",
        "go build 的中间结果, 删了下次编译慢一些",
        ".cache/go-build",
    ),
    cache(
        "gradle-build-cache",
        "Gradle 构建缓存",
        "Gradle 复用的构建产物, 删了下次构建慢一些",
        ".gradle/caches/build-cache-1",
    ),
    Rule {
        risk: Risk::Mid,
        ..cache(
            "maven",
            "Maven 本地仓库",
            "Maven 下载的所有依赖, 删了各项目下次构建要重新下载很多东西",
            ".m2/repository",
        )
    },
    cache(
        "thumbnails",
        "缩略图缓存",
        "文件管理器生成的图片预览, 删了会按需重新生成",
        ".cache/thumbnails",
    ),
    Rule {
        id: "trash",
        title: "回收站",
        what: "已经删到回收站的文件; 清空后找不回来, 只能永久删除",
        risk: Risk::Mid,
        regenerable: false,
        permanent_ok: true,
        trash_ok: false,
        info_only: false,
        min_age_days: 0,
        target: Target::Home(".local/share/Trash"),
    },
    Rule {
        id: "gradle-wrapper",
        title: "旧版 Gradle",
        what: "项目用过的旧版 Gradle 发行包, 保留最近用的两个; 哪个项目还要用会自动重新下载",
        risk: Risk::Low,
        regenerable: true,
        permanent_ok: true,
        trash_ok: true,
        info_only: false,
        min_age_days: 30,
        target: Target::OldVersions {
            dir: ".gradle/wrapper/dists",
            group: Group::All,
            keep: 2,
        },
    },
    Rule {
        id: "playwright",
        title: "旧版 Playwright 浏览器",
        what: "Playwright 下载的旧版浏览器, 每种保留最新一个; 需要时 npx playwright install 重新下载",
        risk: Risk::Low,
        regenerable: true,
        permanent_ok: true,
        trash_ok: true,
        info_only: false,
        min_age_days: 7,
        target: Target::OldVersions {
            dir: ".cache/ms-playwright",
            group: Group::ByStem,
            keep: 1,
        },
    },
    artifact(
        "rust-target",
        "Rust 编译产物 target",
        "cargo 编译生成的目录, 删了下次编译从头来",
        "target",
        &["Cargo.toml"],
        14,
    ),
    artifact(
        "node-modules",
        "node_modules",
        "npm / pnpm 装的依赖, 删了下次 install 重新装",
        "node_modules",
        &["package.json"],
        30,
    ),
    artifact(
        "next",
        "Next.js 构建缓存 .next",
        "next build / dev 生成的目录, 删了下次重新生成",
        ".next",
        &["package.json"],
        14,
    ),
    artifact(
        "docusaurus",
        "Docusaurus 缓存 .docusaurus",
        "Docusaurus 生成的中间文件, 删了下次重新生成",
        ".docusaurus",
        &["package.json"],
        14,
    ),
    Rule {
        risk: Risk::Mid,
        permanent_ok: false,
        ..artifact(
            "web-build",
            "前端构建输出 build",
            "npm run build 生成的目录; 如果它是要发布的成品, 先确认再删",
            "build",
            &["package.json"],
            30,
        )
    },
    worktree("wt-hxoa", ".hxoa/workers"),
    worktree("wt-hxoa-wt", ".hxoa-wt"),
    worktree("wt-tmp-check", ".tmp-check"),
    worktree("wt-wt", ".wt"),
    info(
        "coredump",
        "系统崩溃转储",
        "程序崩溃时 systemd 存下的内存转储; 要 root 才能删, 可以跑 sudo coredumpctl 查看",
        Target::Abs("/var/lib/systemd/coredump"),
    ),
    info(
        "journal",
        "系统日志",
        "systemd 日志占用; 用 sudo journalctl --vacuum-size=500M 缩小, 这里只显示",
        Target::Abs("/var/log/journal"),
    ),
    info(
        "docker",
        "Docker 数据 (rootless)",
        "镜像, 容器和卷; 用 docker system prune 清理, 这里不动它",
        Target::Home(".local/share/docker"),
    ),
    info(
        "podman",
        "Podman 数据",
        "镜像, 容器和卷; 用 podman system prune 清理, 这里不动它",
        Target::Home(".local/share/containers"),
    ),
];

/// What a suggestion is, for the folds of the Storage page
#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash)]
pub enum Category {
    Cache,
    Build,
    Worktree,
    Trash,
    Info,
}

impl Category {
    pub const ALL: [Category; 5] = [
        Category::Cache,
        Category::Build,
        Category::Worktree,
        Category::Trash,
        Category::Info,
    ];

    pub fn label(self) -> &'static str {
        match self {
            Category::Cache => "缓存",
            Category::Build => "构建产物",
            Category::Worktree => "工作树",
            Category::Trash => "回收站",
            Category::Info => "仅提示",
        }
    }

    pub fn key(self) -> &'static str {
        match self {
            Category::Cache => "cache",
            Category::Build => "build",
            Category::Worktree => "worktree",
            Category::Trash => "trash",
            Category::Info => "info",
        }
    }
}

impl Rule {
    pub fn category(&self) -> Category {
        if self.info_only {
            return Category::Info;
        }
        if self.id == "trash" {
            return Category::Trash;
        }
        match self.target {
            Target::Artifact { .. } => Category::Build,
            Target::Worktree { .. } => Category::Worktree,
            _ => Category::Cache,
        }
    }
}

pub fn rule(id: &str) -> Option<&'static Rule> {
    RULES.iter().find(|r| r.id == id)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn rules_fall_into_categories() {
        assert_eq!(rule("trash").map(Rule::category), Some(Category::Trash));
        assert_eq!(rule("uv").map(Rule::category), Some(Category::Cache));
        assert_eq!(
            rule("node-modules").map(Rule::category),
            Some(Category::Build)
        );
        assert!(
            RULES
                .iter()
                .filter(|r| r.info_only)
                .all(|r| r.category() == Category::Info)
        );
    }
}
