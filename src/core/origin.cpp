#include "core/origin.h"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <span>
#include <unordered_set>

#include "core/format.h"
#include "core/paths.h"

namespace hx::origin {
namespace {

using paths::components;
using paths::fileName;
using paths::joinComponents;
using paths::parentDir;
using format::endsWith;
using format::startsWith;

struct SourcePattern {
    SourceKind kind;
    std::string_view name;
    std::span<const std::string_view> exe;
    // For interpreters such as node: the command line must contain one of these
    std::span<const std::string_view> args;
};

constexpr std::string_view kE0[] = {"codex", "codex-linux-x64"};
constexpr std::string_view kE1[] = {"node"};
constexpr std::string_view kA1[] = {"@openai/codex", "/codex.js"};
constexpr std::string_view kE2[] = {"claude"};
constexpr std::string_view kE3[] = {"node", "bun"};
constexpr std::string_view kA3[] = {"claude-code", "@anthropic-ai/claude"};
constexpr std::string_view kE4[] = {"node", "gemini"};
constexpr std::string_view kA4[] = {"gemini-cli", "/gemini"};
constexpr std::string_view kE5[] = {"cursor-agent"};
constexpr std::string_view kE6[] = {"opencode"};
constexpr std::string_view kE7[] = {"aider"};
constexpr std::string_view kE8[] = {"hxoad"};
constexpr std::string_view kE9[] = {"dsh"};
constexpr std::string_view kE10[] = {"code", "code-oss", "codium", "electron"};
constexpr std::string_view kE11[] = {"cursor"};
constexpr std::string_view kE12[] = {"zed", "zed-editor", "zeditor"};
constexpr std::string_view kE13[] = {"java"};
constexpr std::string_view kA13[] = {"com.intellij", "jetbrains"};
constexpr std::string_view kE14[] = {"containerd-shim-runc-v2", "containerd-shim", "conmon"};
constexpr std::string_view kE15[] = {"tmux", "tmux: server"};
constexpr std::string_view kE16[] = {"konsole"};
constexpr std::string_view kE17[] = {"yakuake"};
constexpr std::string_view kE18[] = {"kitty"};
constexpr std::string_view kE19[] = {"alacritty"};
constexpr std::string_view kE20[] = {"wezterm-gui", "wezterm-mux-server"};
constexpr std::string_view kE21[] = {"foot", "footclient"};
constexpr std::string_view kE22[] = {"ghostty"};
constexpr std::string_view kE23[] = {"gnome-terminal-server", "kgx", "ptyxis"};
constexpr std::string_view kE24[] = {"xterm", "tilix", "terminator"};

const SourcePattern kSources[] = {
    {SourceKind::Agent, "Codex", kE0, {}},
    {SourceKind::Agent, "Codex", kE1, kA1},
    {SourceKind::Agent, "Claude Code", kE2, {}},
    {SourceKind::Agent, "Claude Code", kE3, kA3},
    {SourceKind::Agent, "Gemini CLI", kE4, kA4},
    {SourceKind::Agent, "Cursor Agent", kE5, {}},
    {SourceKind::Agent, "opencode", kE6, {}},
    {SourceKind::Agent, "aider", kE7, {}},
    {SourceKind::Agent, "hxoa", kE8, {}},
    {SourceKind::Agent, "dsh", kE9, {}},
    {SourceKind::Ide, "VS Code", kE10, {}},
    {SourceKind::Ide, "Cursor", kE11, {}},
    {SourceKind::Ide, "Zed", kE12, {}},
    {SourceKind::Ide, "JetBrains", kE13, kA13},
    {SourceKind::Container, "container", kE14, {}},
    {SourceKind::Terminal, "tmux", kE15, {}},
    {SourceKind::Terminal, "Konsole", kE16, {}},
    {SourceKind::Terminal, "Yakuake", kE17, {}},
    {SourceKind::Terminal, "Kitty", kE18, {}},
    {SourceKind::Terminal, "Alacritty", kE19, {}},
    {SourceKind::Terminal, "WezTerm", kE20, {}},
    {SourceKind::Terminal, "foot", kE21, {}},
    {SourceKind::Terminal, "Ghostty", kE22, {}},
    {SourceKind::Terminal, "GNOME Terminal", kE23, {}},
    {SourceKind::Terminal, "xterm", kE24, {}},
};

// Unit name prefixes that are really an agent running commands in transient scopes
constexpr std::pair<std::string_view, std::string_view> kAgentUnits[] = {{"dsh-subprocess", "dsh"}, {"hxoa-", "hxoa"}};

void appendCodepoint(std::string &out, unsigned cp) {
    if (cp < 0x80) {
        out += char(cp);
    } else {
        out += char(0xC0 | (cp >> 6));
        out += char(0x80 | (cp & 0x3F));
    }
}

int hexVal(char c) {
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'a' && c <= 'f')
        return c - 'a' + 10;
    if (c >= 'A' && c <= 'F')
        return c - 'A' + 10;
    return -1;
}

// Systemd escapes such as \x2f and \x20; each byte becomes the code point of the same value
std::string unescapeUnit(std::string_view s) {
    std::string out;
    size_t i = 0;
    while (i < s.size()) {
        if (s[i] == '\\' && i + 1 < s.size() && s[i + 1] == 'x') {
            int a = i + 2 < s.size() ? hexVal(s[i + 2]) : -1;
            int b = i + 3 < s.size() ? hexVal(s[i + 3]) : -1;
            if (a >= 0 && b >= 0) {
                appendCodepoint(out, unsigned(a * 16 + b));
                i += 4;
            } else {
                out += "\\x";
                i += 2;
            }
        } else {
            out += s[i++];
        }
    }
    return out;
}

std::string_view containerId(const std::vector<std::string> &cmdline) {
    for (size_t i = 0; i + 1 < cmdline.size(); ++i)
        if (cmdline[i] == "-id" || cmdline[i] == "--cid" || cmdline[i] == "-c")
            return std::string_view(cmdline[i + 1]).substr(0, 12);
    return {};
}

// Processes that adopt orphans: init, the per-user systemd and container shims
bool isReaper(const procfs::ProcInfo &p) {
    return p.pid == 1 || p.comm == "systemd" || startsWith(p.comm, "containerd-shim");
}

std::string trimEnd(std::string_view s, std::string_view suf) {
    while (!suf.empty() && endsWith(s, suf))
        s.remove_suffix(suf.size());
    return std::string(s);
}

// Rust's Debug text of a string, as used inside the group id key
std::string debugStr(std::string_view s) {
    std::string out = "\"";
    for (unsigned char c : s) {
        switch (c) {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        case '\0': out += "\\0"; break;
        default:
            if (c < 0x20 || c == 0x7f) {
                char buf[16];
                std::snprintf(buf, sizeof buf, "\\u{%x}", c);
                out += buf;
            } else {
                out += char(c);
            }
        }
    }
    return out + "\"";
}

std::string debugOpt(const std::optional<std::string> &v) { return v ? "Some(" + debugStr(*v) + ")" : "None"; }

} // namespace

std::string_view label(SourceKind k) {
    switch (k) {
    case SourceKind::Agent: return "Agent";
    case SourceKind::Ide: return "编辑器";
    case SourceKind::Terminal: return "终端";
    case SourceKind::App: return "应用";
    case SourceKind::Container: return "容器";
    case SourceKind::Unit: return "系统服务";
    case SourceKind::Orphan: return "无主进程";
    case SourceKind::Unknown: return "未知";
    }
    return {};
}

std::string_view key(SourceKind k) {
    switch (k) {
    case SourceKind::Agent: return "agent";
    case SourceKind::Ide: return "ide";
    case SourceKind::Terminal: return "terminal";
    case SourceKind::App: return "app";
    case SourceKind::Container: return "container";
    case SourceKind::Unit: return "unit";
    case SourceKind::Orphan: return "orphan";
    case SourceKind::Unknown: return "unknown";
    }
    return {};
}

std::string_view debugName(SourceKind k) {
    switch (k) {
    case SourceKind::Agent: return "Agent";
    case SourceKind::Ide: return "Ide";
    case SourceKind::Terminal: return "Terminal";
    case SourceKind::App: return "App";
    case SourceKind::Container: return "Container";
    case SourceKind::Unit: return "Unit";
    case SourceKind::Orphan: return "Orphan";
    case SourceKind::Unknown: return "Unknown";
    }
    return {};
}

std::string Source::display() const {
    std::string l(label(kind));
    if (kind == SourceKind::Orphan || kind == SourceKind::Unknown)
        return l + " (" + name + ")";
    if (pid)
        return l + " " + name + " (pid " + std::to_string(*pid) + ")";
    return l + " " + name;
}

std::string Workspace::display() const {
    std::optional<std::string> p;
    if (project) {
        auto n = fileName(*project);
        if (!n.empty())
            p = n;
    }
    if (p && worktree)
        return *p + " · " + *worktree;
    if (p)
        return *p;
    if (worktree)
        return *worktree;
    return "-";
}

WorktreeSplit worktreeOf(const std::string &path) {
    auto parts = components(path);
    std::vector<std::string> labels;
    std::optional<size_t> projectEnd;
    size_t i = 0;
    while (i < parts.size()) {
        auto next = [&](size_t k) -> std::optional<std::string_view> {
            if (i + k < parts.size())
                return parts[i + k];
            return std::nullopt;
        };
        std::optional<std::pair<std::string, size_t>> hit;
        auto n1 = next(1), n2 = next(2);
        if (parts[i] == ".hxoa" && n1 == "workers" && n2)
            hit = {"workers/" + std::string(*n2), 3};
        else if (parts[i] == ".hxoa-wt" && n1)
            hit = {"wt/" + std::string(*n1), 2};
        else if (parts[i] == ".tmp-check" && n1 == "wt" && n2)
            hit = {"tmp-check/" + std::string(*n2), 3};
        else if ((parts[i] == ".wt" || parts[i] == ".worktrees") && n1)
            hit = {"wt/" + std::string(*n1), 2};
        if (hit) {
            if (!projectEnd)
                projectEnd = i;
            labels.push_back(hit->first);
            i += hit->second;
        } else {
            ++i;
        }
    }
    WorktreeSplit out;
    if (projectEnd)
        out.project = joinComponents(std::span(parts).first(*projectEnd));
    if (!labels.empty()) {
        std::string w;
        for (size_t k = 0; k < labels.size(); ++k)
            w += (k ? " / " : "") + labels[k];
        out.worktree = w;
    }
    return out;
}

std::optional<Unit> unitFromCgroup(std::string_view cgroup) {
    std::vector<std::string_view> comps;
    size_t pos = 0;
    while (true) {
        auto sl = cgroup.find('/', pos);
        comps.push_back(cgroup.substr(pos, sl == std::string_view::npos ? std::string_view::npos : sl - pos));
        if (sl == std::string_view::npos)
            break;
        pos = sl + 1;
    }
    auto leafIt = std::find_if(comps.rbegin(), comps.rend(), [](std::string_view c) {
        return c != "main.scope" && c != "init.scope" && (endsWith(c, ".service") || endsWith(c, ".scope"));
    });
    if (leafIt == comps.rend())
        return std::nullopt;
    std::string_view leaf = *leafIt;
    bool isScope = endsWith(leaf, ".scope");
    std::string base = trimEnd(trimEnd(leaf, ".service"), ".scope");
    bool isApp = startsWith(base, "app-");
    if (isApp)
        base = base.substr(4);
    std::string name = base.substr(0, base.find('@'));
    if (isScope) {
        auto dash = name.rfind('-');
        if (dash != std::string::npos) {
            auto tail = std::string_view(name).substr(dash + 1);
            if (std::all_of(tail.begin(), tail.end(), [](char c) { return std::isxdigit((unsigned char)c); }))
                name = name.substr(0, dash);
        }
    }
    for (auto [prefix, agent] : kAgentUnits)
        if (startsWith(name, prefix))
            return Unit{SourceKind::Agent, std::string(agent)};
    std::string un = unescapeUnit(name);
    std::string_view n = un;
    if (auto sl = n.rfind('/'); sl != std::string_view::npos)
        n = n.substr(sl + 1);
    bool reverseDns = startsWith(n, "org.") || startsWith(n, "com.") || startsWith(n, "net.") ||
                      startsWith(n, "io.") || startsWith(n, "dev.");
    if (reverseDns)
        if (auto dot = n.rfind('.'); dot != std::string_view::npos)
            n = n.substr(dot + 1);
    return Unit{isApp ? SourceKind::App : SourceKind::Unit, std::string(n)};
}

std::optional<Source> classifySource(const procfs::ProcInfo &p) {
    auto exe = p.exeName();
    auto cmd = p.joinedCmdline();
    for (const auto &s : kSources) {
        bool exeOk = std::any_of(s.exe.begin(), s.exe.end(), [&](auto e) { return e == exe || e == p.comm; });
        bool argOk = s.args.empty() ||
                     std::any_of(s.args.begin(), s.args.end(), [&](auto a) { return cmd.find(a) != std::string::npos; });
        if (!exeOk || !argOk)
            continue;
        std::string name(s.name);
        if (s.kind == SourceKind::Container) {
            auto id = containerId(p.cmdline);
            if (!id.empty())
                name = std::string(id);
        }
        return Source{s.kind, name, p.pid};
    }
    return std::nullopt;
}

std::optional<std::string> RepoCache::repoRoot(const std::string &dir) {
    if (auto it = map_.find(dir); it != map_.end())
        return it->second;
    if (map_.size() > 4096)
        map_.clear();
    std::optional<std::string> root;
    std::error_code ec;
    for (std::string d = dir; !d.empty();) {
        if (std::filesystem::exists(d + (d == "/" ? ".git" : "/.git"), ec)) {
            root = d;
            break;
        }
        auto parent = parentDir(d);
        if (parent == d || parent.empty())
            break;
        d = parent;
    }
    map_.emplace(dir, root);
    return root;
}

Workspace RepoCache::workspace(const std::optional<std::string> &cwd) {
    if (!cwd)
        return {};
    auto root = repoRoot(*cwd);
    auto split = worktreeOf(*cwd);
    return Workspace{split.project ? split.project : root, split.worktree, root};
}

std::pair<Source, std::vector<int>> findSource(const Snapshot &snap, const std::unordered_map<int, Source> &sources,
                                               int pid) {
    std::vector<int> chain;
    std::optional<int> cur;
    if (auto it = snap.procs.find(pid); it != snap.procs.end())
        cur = it->second.info.ppid;
    while (cur) {
        int ppid = *cur;
        auto pit = snap.procs.find(ppid);
        if (pit == snap.procs.end())
            break;
        chain.push_back(ppid);
        if (auto sit = sources.find(ppid); sit != sources.end()) {
            Source src = sit->second;
            // helpers of one app (VS Code's pty host, extension host) roll up to its topmost process
            const Proc *top = &pit->second;
            while (true) {
                auto up = snap.procs.find(top->info.ppid);
                if (up == snap.procs.end())
                    break;
                auto us = sources.find(up->second.info.pid);
                if (us == sources.end() || us->second.name != src.name || chain.size() >= 64)
                    break;
                chain.push_back(up->second.info.pid);
                src.pid = up->second.info.pid;
                top = &up->second;
            }
            return {src, chain};
        }
        if (ppid <= 1 || chain.size() > 64)
            break;
        cur = pit->second.info.ppid;
    }
    std::optional<Unit> unit;
    if (auto it = snap.procs.find(pid); it != snap.procs.end())
        unit = unitFromCgroup(it->second.info.cgroup);
    bool endedAtReaper = false;
    if (!chain.empty())
        if (auto it = snap.procs.find(chain.back()); it != snap.procs.end())
            endedAtReaper = isReaper(it->second.info);
    if (unit)
        return {Source{unit->kind, unit->name, std::nullopt}, chain};
    if (endedAtReaper)
        return {Source{SourceKind::Orphan, "启动它的程序已经退出", std::nullopt}, chain};
    return {Source{SourceKind::Unknown, "-", std::nullopt}, chain};
}

std::string groupId(const Source &source, const Workspace &ws) {
    std::string key = std::string(debugName(source.kind)) + "|" + source.name + "|" +
                      (source.pid ? "Some(" + std::to_string(*source.pid) + ")" : "None") + "|" +
                      debugOpt(ws.project) + "|" + debugOpt(ws.worktree);
    std::uint64_t h = 0xcbf29ce484222325ull;
    for (unsigned char b : key)
        h = (h ^ b) * 0x100000001b3ull;
    char buf[16];
    std::snprintf(buf, sizeof buf, "%012llx", (unsigned long long)(h & 0xffffffffffffull));
    return buf;
}

std::map<int, Attribution> attribute(const Snapshot &snap, RepoCache &repos) {
    std::unordered_map<int, Source> sources;
    for (const auto &[pid, p] : snap.procs)
        if (auto s = classifySource(p.info))
            sources.emplace(pid, *s);
    std::map<int, Attribution> out;
    for (const auto &[pid, p] : snap.procs) {
        auto [source, chain] = findSource(snap, sources, pid);
        Attribution a;
        a.workspace = repos.workspace(p.info.cwd);
        a.groupId = groupId(source, a.workspace);
        a.rule = rules::match(p.info);
        a.isSource = sources.contains(pid);
        a.source = std::move(source);
        a.chain = std::move(chain);
        out.emplace(pid, std::move(a));
    }
    return out;
}

std::vector<Group> groups(const Snapshot &snap, const std::map<int, Attribution> &attrs) {
    std::vector<Group> out;
    std::unordered_map<std::string, size_t> index;
    for (const auto &[pid, a] : attrs) {
        const auto &p = snap.procs.at(pid);
        auto [it, fresh] = index.emplace(a.groupId, out.size());
        if (fresh)
            out.push_back(Group{a.groupId, a.source, a.workspace, {}, 0, 0, 0});
        auto &g = out[it->second];
        g.pids.push_back(pid);
        g.rssBytes += p.info.rssBytes;
        g.swapBytes += p.info.swapBytes;
        g.cpuPercent += p.cpuNow.value_or(p.cpuLifetime) * 100.0;
    }
    std::stable_sort(out.begin(), out.end(),
                     [](const Group &a, const Group &b) { return a.rssBytes + a.swapBytes > b.rssBytes + b.swapBytes; });
    return out;
}

} // namespace hx::origin
