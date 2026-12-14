// Who started a process (agent, IDE, terminal or systemd unit) and which repo or worktree it works in
#pragma once

#include <map>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include "core/collector.h"
#include "core/rules.h"

namespace hx::origin {

enum class SourceKind { Agent, Ide, Terminal, App, Container, Unit, Orphan, Unknown };
std::string_view label(SourceKind k);
std::string_view key(SourceKind k);       // snake_case for JSON
std::string_view debugName(SourceKind k); // the Rust variant name, part of the group id hash

struct Source {
    SourceKind kind = SourceKind::Unknown;
    std::string name;
    // The ancestor process that is the source; none for systemd units
    std::optional<int> pid;
    std::string display() const;
    bool operator==(const Source &) const = default;
};

struct Workspace {
    // Main project dir: the part before any agent worktree marker, or the git root
    std::optional<std::string> project;
    // Agent worktree label such as workers/oa_2-1 / wt/612-p3
    std::optional<std::string> worktree;
    std::optional<std::string> repoRoot;
    std::string display() const;
    bool operator==(const Workspace &) const = default;
};

struct WorktreeSplit {
    std::optional<std::string> project;
    std::optional<std::string> worktree;
};
// Agent worktree markers: .hxoa/workers/<id>, .hxoa-wt/<name>, .tmp-check/wt/<name>, .wt/<name>, .worktrees/<name>
WorktreeSplit worktreeOf(const std::string &path);

struct Unit {
    SourceKind kind;
    std::string name;
    bool operator==(const Unit &) const = default;
};
// app-org.kde.konsole-1234.scope -> (App, konsole), verge-mihomo.service -> (Unit, verge-mihomo)
std::optional<Unit> unitFromCgroup(std::string_view cgroup);
// Some(source) when this process is itself an agent, IDE or terminal
std::optional<Source> classifySource(const procfs::ProcInfo &p);

class RepoCache {
public:
    std::optional<std::string> repoRoot(const std::string &dir);
    Workspace workspace(const std::optional<std::string> &cwd);

private:
    std::unordered_map<std::string, std::optional<std::string>> map_;
};

struct Attribution {
    const rules::Rule *rule = nullptr;
    Source source;
    // Ancestors from the parent up to the source
    std::vector<int> chain;
    Workspace workspace;
    std::string groupId;
    // The process is itself an agent, IDE or terminal; ending a group never touches it
    bool isSource = false;
};

struct Group {
    std::string id;
    Source source;
    Workspace workspace;
    std::vector<int> pids;
    std::uint64_t rssBytes = 0;
    std::uint64_t swapBytes = 0;
    double cpuPercent = 0;
};

// Walk up the parent chain to the nearest agent, IDE or terminal; fall back to the systemd unit
std::pair<Source, std::vector<int>> findSource(const Snapshot &snap, const std::unordered_map<int, Source> &sources,
                                               int pid);
// Stable 12-hex-digit id (FNV-1a over the same key text as v0.2.1)
std::string groupId(const Source &source, const Workspace &ws);
std::map<int, Attribution> attribute(const Snapshot &snap, RepoCache &repos);
// Sorted by memory plus swap, largest first
std::vector<Group> groups(const Snapshot &snap, const std::map<int, Attribution> &attrs);

} // namespace hx::origin
