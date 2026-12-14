#include "core/storage/rules.h"

namespace hx::storage {
namespace {

constexpr std::string_view kCargo[] = {"Cargo.toml"};
constexpr std::string_view kPackage[] = {"package.json"};

constexpr Rule cache(std::string_view id, std::string_view title, std::string_view what, std::string_view path,
                     Risk risk = Risk::Low) {
    return Rule{id, title, what, risk, true, true, true, false, 0, TargetKind::Home, path};
}

constexpr Rule info(std::string_view id, std::string_view title, std::string_view what, TargetKind kind,
                    std::string_view path) {
    return Rule{id, title, what, Risk::High, false, false, false, true, 0, kind, path};
}

constexpr Rule artifact(std::string_view id, std::string_view title, std::string_view what, std::string_view name,
                        std::span<const std::string_view> marker, std::uint64_t days, Risk risk = Risk::Low,
                        bool permanentOk = true) {
    return Rule{id, title, what, risk, true, permanentOk, true, false, days, TargetKind::Artifact, name, false, 0,
                marker, true};
}

constexpr Rule worktree(std::string_view id, std::string_view parent) {
    return Rule{id, "Agent 留下的工作树",
                "Agent 开的临时 git 工作树, 没有未提交的改动, 分支也已合进主线; 删掉后在主仓库跑 git worktree prune 清掉登记",
                Risk::Mid, false, false, true, false, 1, TargetKind::Worktree, parent};
}

const Rule kRules[] = {
    cache("pip", "pip 下载缓存", "pip 装过的包的安装包缓存, 删了下次安装会重新下载", ".cache/pip"),
    cache("uv", "uv 缓存", "uv 下载和解包过的 Python 包, 删了下次会重新下载", ".cache/uv"),
    cache("npm", "npm 缓存", "npm 下载过的包, 删了下次 npm install 重新下载", ".npm/_cacache"),
    cache("pnpm", "pnpm 包仓库", "pnpm 的全局包仓库, 删了各项目下次安装时重新下载", ".local/share/pnpm/store"),
    cache("yarn", "yarn 缓存", "yarn 下载过的包, 删了下次安装重新下载", ".cache/yarn"),
    cache("cargo-cache", "Cargo 下载的 crate 包", "Rust 依赖的压缩包, 删了下次编译重新下载", ".cargo/registry/cache"),
    cache("cargo-src", "Cargo 解开的 crate 源码", "由上面的压缩包解开, 删了下次编译重新解开或下载",
          ".cargo/registry/src"),
    cache("go-build", "Go 编译缓存", "go build 的中间结果, 删了下次编译慢一些", ".cache/go-build"),
    cache("gradle-build-cache", "Gradle 构建缓存", "Gradle 复用的构建产物, 删了下次构建慢一些",
          ".gradle/caches/build-cache-1"),
    cache("maven", "Maven 本地仓库", "Maven 下载的所有依赖, 删了各项目下次构建要重新下载很多东西", ".m2/repository",
          Risk::Mid),
    cache("thumbnails", "缩略图缓存", "文件管理器生成的图片预览, 删了会按需重新生成", ".cache/thumbnails"),
    Rule{"trash", "回收站", "已经删到回收站的文件; 清空后找不回来, 只能永久删除", Risk::Mid, false, true, false, false,
         0, TargetKind::Home, ".local/share/Trash"},
    Rule{"gradle-wrapper", "旧版 Gradle",
         "项目用过的旧版 Gradle 发行包, 保留最近用的两个; 哪个项目还要用会自动重新下载", Risk::Low, true, true, true,
         false, 30, TargetKind::OldVersions, ".gradle/wrapper/dists", false, 2},
    Rule{"playwright", "旧版 Playwright 浏览器",
         "Playwright 下载的旧版浏览器, 每种保留最新一个; 需要时 npx playwright install 重新下载", Risk::Low, true, true,
         true, false, 7, TargetKind::OldVersions, ".cache/ms-playwright", true, 1},
    artifact("rust-target", "Rust 编译产物 target", "cargo 编译生成的目录, 删了下次编译从头来", "target", kCargo, 14),
    artifact("node-modules", "node_modules", "npm / pnpm 装的依赖, 删了下次 install 重新装", "node_modules", kPackage,
             30),
    artifact("next", "Next.js 构建缓存 .next", "next build / dev 生成的目录, 删了下次重新生成", ".next", kPackage, 14),
    artifact("docusaurus", "Docusaurus 缓存 .docusaurus", "Docusaurus 生成的中间文件, 删了下次重新生成", ".docusaurus",
             kPackage, 14),
    artifact("web-build", "前端构建输出 build", "npm run build 生成的目录; 如果它是要发布的成品, 先确认再删", "build",
             kPackage, 30, Risk::Mid, false),
    worktree("wt-hxoa", ".hxoa/workers"),
    worktree("wt-hxoa-wt", ".hxoa-wt"),
    worktree("wt-tmp-check", ".tmp-check"),
    worktree("wt-wt", ".wt"),
    info("coredump", "系统崩溃转储",
         "程序崩溃时 systemd 存下的内存转储; 要 root 才能删, 可以跑 sudo coredumpctl 查看", TargetKind::Abs,
         "/var/lib/systemd/coredump"),
    info("journal", "系统日志", "systemd 日志占用; 用 sudo journalctl --vacuum-size=500M 缩小, 这里只显示",
         TargetKind::Abs, "/var/log/journal"),
    info("docker", "Docker 数据 (rootless)", "镜像, 容器和卷; 用 docker system prune 清理, 这里不动它",
         TargetKind::Home, ".local/share/docker"),
    info("podman", "Podman 数据", "镜像, 容器和卷; 用 podman system prune 清理, 这里不动它", TargetKind::Home,
         ".local/share/containers"),
};

} // namespace

std::string_view riskLabel(Risk r) { return r == Risk::Low ? "低风险" : r == Risk::Mid ? "中风险" : "高风险"; }
std::string_view riskKey(Risk r) { return r == Risk::Low ? "low" : r == Risk::Mid ? "mid" : "high"; }

std::string_view categoryLabel(Category c) {
    switch (c) {
    case Category::Cache: return "缓存";
    case Category::Build: return "构建产物";
    case Category::Worktree: return "工作树";
    case Category::Trash: return "回收站";
    case Category::Info: return "仅提示";
    }
    return {};
}

std::string_view categoryKey(Category c) {
    switch (c) {
    case Category::Cache: return "cache";
    case Category::Build: return "build";
    case Category::Worktree: return "worktree";
    case Category::Trash: return "trash";
    case Category::Info: return "info";
    }
    return {};
}

Category Rule::category() const {
    if (infoOnly)
        return Category::Info;
    if (id == "trash")
        return Category::Trash;
    if (kind == TargetKind::Artifact)
        return Category::Build;
    if (kind == TargetKind::Worktree)
        return Category::Worktree;
    return Category::Cache;
}

std::span<const Rule> cleanRules() { return kRules; }

const Rule *cleanRule(std::string_view id) {
    for (const auto &r : kRules)
        if (r.id == id)
            return &r;
    return nullptr;
}

} // namespace hx::storage
