#include "core/analysis.h"

#include <algorithm>

#include "core/ports.h"

namespace hx {

Analysis Analysis::build(Snapshot snap, origin::RepoCache &repos) {
    std::vector<int> own;
    for (const auto &[pid, p] : snap.procs)
        if (p.info.uid == snap.ownUid)
            own.push_back(pid);
    auto ports = ports::byPid(own);
    return withPorts(std::move(snap), repos, std::move(ports));
}

Analysis Analysis::withPorts(Snapshot snap, origin::RepoCache &repos,
                             std::map<int, std::vector<std::uint16_t>> ports) {
    Analysis a;
    a.attrs = origin::attribute(snap, repos);
    a.groups = origin::groups(snap, a.attrs);
    a.snap = std::move(snap);
    a.ports = std::move(ports);
    return a;
}

std::vector<std::uint16_t> Analysis::groupPorts(const origin::Group &g) const {
    std::vector<std::uint16_t> out;
    for (int pid : g.pids)
        if (auto it = ports.find(pid); it != ports.end())
            out.insert(out.end(), it->second.begin(), it->second.end());
    std::sort(out.begin(), out.end());
    out.erase(std::unique(out.begin(), out.end()), out.end());
    return out;
}

std::string_view Analysis::protectedReason(int pid) const {
    const auto &p = snap.procs.at(pid);
    if (pid <= 1 || pid == snap.ownPid)
        return "系统或 HX-Top 自己";
    if (p.info.uid != snap.ownUid)
        return "属于其他用户";
    const auto &a = attrs.at(pid);
    if (a.isSource)
        return "是来源本身 (Agent, 编辑器或终端)";
    if (a.rule && a.rule->safety == rules::Safety::Keep && a.rule->id != "shell")
        return "属于桌面或系统组件";
    return {};
}

std::vector<kill::Target> Analysis::groupTargets(const origin::Group &g) const {
    std::vector<kill::Target> out;
    for (int pid : g.pids)
        if (protectedReason(pid).empty())
            out.push_back({pid, snap.procs.at(pid).info.startTicks});
    return out;
}

} // namespace hx
