#include "core/storage/suggest.h"

#include <algorithm>
#include <climits>
#include <cstdio>
#include <ctime>
#include <dirent.h>
#include <filesystem>
#include <map>
#include <set>
#include <sys/stat.h>

#include "core/format.h"
#include "core/json.h"
#include "core/paths.h"
#include "core/run.h"

namespace hx::storage {
namespace {

std::uint32_t fnv(std::string_view s) {
    std::uint32_t h = 0x811c9dc5u;
    for (unsigned char b : s)
        h = (h ^ b) * 0x01000193u;
    return h;
}

Suggestion make(const Rule *rule, std::string path, std::uint64_t bytes, std::optional<std::string> note) {
    char buf[16];
    std::snprintf(buf, sizeof buf, "-%06x", fnv(path) & 0xffffff);
    return Suggestion{std::string(rule->id) + buf, rule, std::move(path), bytes, std::move(note)};
}

bool isRealDir(const std::string &p) {
    struct stat st;
    return ::lstat(p.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
}

bool isFile(const std::string &p) {
    struct stat st;
    return ::stat(p.c_str(), &st) == 0 && S_ISREG(st.st_mode);
}

bool exists(const std::string &p) {
    struct stat st;
    return ::stat(p.c_str(), &st) == 0;
}

std::int64_t mtime(const std::string &p) {
    struct stat st;
    return ::lstat(p.c_str(), &st) == 0 ? st.st_mtim.tv_sec : 0;
}

// size from the scan when the path is inside it, otherwise a small scan of its own
std::pair<std::uint64_t, std::optional<std::string>> sizeOf(const Tree *tree, const std::string &p) {
    static const std::string partial = "有内容读不了, 实际可能更大";
    if (tree)
        if (auto id = tree->find(p)) {
            const auto &n = tree->node(*id);
            return {n.total, n.unreadable ? std::optional(partial) : std::nullopt};
        }
    auto t = scan(p, 0);
    if (!t)
        return {0, std::string("读不了这个目录")};
    return {t->stats.bytes, t->stats.errors > 0 ? std::optional(partial) : std::nullopt};
}

// newest mtime of the directory and the directories right under it
std::int64_t newestMtime(const Tree &tree, std::uint32_t id) {
    auto m = tree.node(id).mtime;
    tree.forEachChild(id, [&](std::uint32_t c) { m = std::max(m, tree.node(c).mtime); });
    return m;
}

std::optional<std::string> git(const std::string &dir, std::vector<std::string> args) {
    args.insert(args.begin(), {"git", "-C", dir});
    auto r = run::capture(args);
    if (!r.ok())
        return std::nullopt;
    return r.out;
}

struct Ctx {
    const Tree *tree;
    std::string home;
    std::int64_t now;
    std::map<std::string, std::optional<std::string>> gitRoots;

    // the repository root holding this directory, if any
    std::optional<std::string> gitRoot(const std::string &dir) {
        std::vector<std::string> seen;
        std::optional<std::string> found;
        for (std::string d = dir; !d.empty();) {
            if (auto it = gitRoots.find(d); it != gitRoots.end()) {
                found = it->second;
                break;
            }
            seen.push_back(d);
            if (exists(paths::join(d, ".git"))) {
                found = d;
                break;
            }
            if (d == home || d == "/")
                break;
            d = paths::parentDir(d);
        }
        for (auto &d : seen)
            gitRoots[d] = found;
        return found;
    }

    bool oldEnough(std::int64_t m, std::uint64_t days) const { return now - m >= std::int64_t(days * 86400); }
};

std::string stem(const std::string &name) {
    auto i = name.rfind('-');
    if (i == std::string::npos)
        return name;
    auto tail = std::string_view(name).substr(i + 1);
    if (std::all_of(tail.begin(), tail.end(), [](char c) { return c >= '0' && c <= '9'; }))
        return name.substr(0, i);
    return name;
}

std::vector<Suggestion> oldVersions(const Ctx &ctx, const Rule *rule, const std::string &dir) {
    std::vector<Suggestion> out;
    DIR *d = ::opendir(dir.c_str());
    if (!d)
        return out;
    std::map<std::string, std::vector<std::pair<std::int64_t, std::string>>> groups;
    while (auto *e = ::readdir(d)) {
        std::string name = e->d_name;
        if (name == "." || name == "..")
            continue;
        auto p = paths::join(dir, name);
        if (!isRealDir(p))
            continue;
        groups[rule->byStem ? stem(format::lossy(name)) : std::string()].emplace_back(mtime(p), p);
    }
    ::closedir(d);
    for (auto &[k, entries] : groups) {
        std::stable_sort(entries.begin(), entries.end(), [](auto &a, auto &b) { return a.first > b.first; });
        for (std::size_t i = rule->keep; i < entries.size(); ++i)
            if (ctx.oldEnough(entries[i].first, rule->minAgeDays)) {
                auto [bytes, note] = sizeOf(ctx.tree, entries[i].second);
                out.push_back(make(rule, entries[i].second, bytes, note));
            }
    }
    return out;
}

void worktrees(const Ctx &ctx, const Tree &tree, std::uint32_t id, const std::string &name, const std::string &path,
               std::set<std::uint32_t> &taken, std::vector<Suggestion> &out) {
    for (const auto &rule : cleanRules()) {
        if (rule.kind != TargetKind::Worktree)
            continue;
        auto parent = rule.path;
        auto slash = parent.rfind('/');
        auto leaf = slash == std::string_view::npos ? parent : parent.substr(slash + 1);
        if (leaf != name || !format::endsWith(path, parent))
            continue;
        // the directory may be a worktree itself (.tmp-check) or hold several
        std::vector<std::uint32_t> dirs{id};
        tree.forEachChild(id, [&](std::uint32_t c) { dirs.push_back(c); });
        for (auto dd : dirs) {
            auto p = tree.path(dd);
            if (worktreeNotDone(p).empty() && ctx.oldEnough(newestMtime(tree, dd), rule.minAgeDays)) {
                taken.insert(dd);
                out.push_back(make(&rule, p, tree.node(dd).total, std::nullopt));
            }
        }
        break;
    }
}

void artifacts(Ctx &ctx, const Tree &tree, std::vector<Suggestion> &out) {
    std::set<std::uint32_t> taken;
    auto ids = tree.candidates;
    std::sort(ids.begin(), ids.end());
    for (auto id : ids) {
        auto chain = tree.ancestry(id);
        // nested build dirs inside node_modules or an already listed artifact are covered by it
        bool covered = std::any_of(chain.begin(), chain.end() - 1, [&](std::uint32_t a) {
            const auto &n = tree.node(a).name;
            return taken.contains(a) || n == "node_modules" || n == ".git";
        });
        if (covered)
            continue;
        const auto &name = tree.node(id).name;
        auto path = tree.path(id);
        auto parent = paths::parentDir(path);
        if (parent.empty())
            parent = "/";
        for (const auto &rule : cleanRules()) {
            if (rule.kind != TargetKind::Artifact || rule.path != name)
                continue;
            if (std::none_of(rule.markers.begin(), rule.markers.end(),
                             [&](std::string_view m) { return isFile(paths::join(parent, m)); }))
                continue;
            auto root = ctx.gitRoot(parent);
            // the project counts as touched when its own folders or its git index changed
            auto touched = std::max({newestMtime(tree, id), newestMtime(tree, tree.node(id).parent),
                                     root ? mtime(paths::join(*root, ".git/index")) : std::int64_t(0)});
            if ((root || !rule.needGit) && ctx.oldEnough(touched, rule.minAgeDays)) {
                taken.insert(id);
                out.push_back(make(&rule, path, tree.node(id).total, std::nullopt));
                break;
            }
        }
        worktrees(ctx, tree, id, name, path, taken, out);
    }
}

} // namespace

void Suggestion::write(json::Writer &w) const {
    w.beginObject()
        .field("id", id)
        .field("rule", rule->id)
        .field("title", rule->title)
        .field("what", rule->what)
        .field("path", format::lossy(path))
        .field("bytes", bytes)
        .field("risk", riskKey(rule->risk))
        .field("regenerable", rule->regenerable)
        .field("permanent_ok", rule->permanentOk)
        .field("trash_ok", rule->trashOk)
        .field("info_only", rule->infoOnly);
    if (note)
        w.field("note", *note);
    w.endObject();
}

std::string worktreeNotDone(const std::string &dir) {
    if (!isFile(paths::join(dir, ".git")))
        return "不是 git 工作树";
    auto st = git(dir, {"status", "--porcelain"});
    if (!st)
        return "git 读不了它";
    if (!format::trim(*st).empty())
        return "有未提交的改动";
    for (const char *r : {"origin/main", "origin/master", "main", "master"})
        if (git(dir, {"rev-parse", "--verify", "-q", r}) && git(dir, {"merge-base", "--is-ancestor", "HEAD", r}))
            return {};
    return "分支还没合进主线";
}

std::vector<Suggestion> suggest(const Tree *tree, const std::string &home) {
    Ctx ctx{tree, home, std::int64_t(std::time(nullptr)), {}};
    std::vector<Suggestion> out;
    for (const auto &rule : cleanRules()) {
        switch (rule.kind) {
        case TargetKind::Home:
        case TargetKind::Abs: {
            auto p = rule.kind == TargetKind::Home ? paths::join(home, rule.path) : std::string(rule.path);
            if (isRealDir(p)) {
                auto [bytes, note] = sizeOf(tree, p);
                out.push_back(make(&rule, p, bytes, note));
            }
            break;
        }
        case TargetKind::OldVersions: {
            auto v = oldVersions(ctx, &rule, paths::join(home, rule.path));
            out.insert(out.end(), v.begin(), v.end());
            break;
        }
        default: break;
        }
    }
    if (tree)
        artifacts(ctx, *tree, out);
    std::erase_if(out, [](const Suggestion &s) { return s.bytes == 0 && !s.note; });
    std::stable_sort(out.begin(), out.end(), [](const Suggestion &a, const Suggestion &b) { return a.bytes > b.bytes; });
    return out;
}

std::optional<std::string> home() {
    const char *h = std::getenv("HOME");
    if (!h)
        return std::nullopt;
    char real[PATH_MAX];
    if (!::realpath(h, real))
        return std::nullopt;
    return std::string(real);
}

} // namespace hx::storage
