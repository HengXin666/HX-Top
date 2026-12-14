#include "core/procs_model.h"

#include <QString>
#include <algorithm>

#include "core/shares.h"

namespace hx::procs {
namespace {

constexpr std::size_t kMaxGroups = 60;
constexpr std::size_t kMaxFlat = 300;
constexpr std::uint64_t kMinGroupBytes = 16ull << 20;

std::string lower(const std::string &s) { return QString::fromStdString(s).toLower().toStdString(); }

std::optional<GroupModel> model(const Analysis &a, std::string key, std::string name,
                                const std::vector<const origin::Group *> &groups, const std::string &q) {
    GroupModel m;
    for (const auto *g : groups)
        for (int pid : g->pids)
            if (matches(a, pid, q))
                m.pids.push_back(pid);
    if (m.pids.empty())
        return std::nullopt;
    std::stable_sort(m.pids.begin(), m.pids.end(),
                     [&](int x, int y) { return a.snap.procs.at(x).memBytes() > a.snap.procs.at(y).memBytes(); });
    for (int pid : m.pids) {
        m.mem += a.snap.procs.at(pid).memBytes();
        m.cpu += cpuOf(a, pid);
    }
    const auto &g = *groups[0];
    if (g.source.kind == origin::SourceKind::App || g.source.kind == origin::SourceKind::Ide)
        m.hints.push_back(g.source.name);
    m.hints.push_back(name);
    m.hints.emplace_back(a.snap.procs.at(m.pids[0]).info.exeName());
    std::vector<std::string> sub{groups.size() > 1 ? std::to_string(groups.size()) + " 组"
                                                   : std::string(origin::label(g.source.kind))};
    if (g.workspace.project && groups.size() == 1)
        sub.push_back("项目");
    sub.push_back(std::to_string(m.pids.size()) + " 个进程");
    std::vector<std::uint16_t> ports;
    for (const auto *gg : groups) {
        auto p = a.groupPorts(*gg);
        ports.insert(ports.end(), p.begin(), p.end());
    }
    std::sort(ports.begin(), ports.end());
    ports.erase(std::unique(ports.begin(), ports.end()), ports.end());
    if (auto t = portsText(ports); !t.empty())
        sub.push_back(t);
    for (std::size_t i = 0; i < sub.size(); ++i)
        m.sub += (i ? " · " : "") + sub[i];
    m.key = std::move(key);
    m.name = std::move(name);
    return m;
}

bool shown(const Analysis &a, const origin::Group &g, const std::string &q) {
    return !q.empty() || g.rssBytes + g.swapBytes >= kMinGroupBytes || !a.groupPorts(g).empty();
}

} // namespace

double cpuOf(const Analysis &a, int pid) {
    const auto &p = a.snap.procs.at(pid);
    return p.cpuNow.value_or(p.cpuLifetime) * 100.0;
}

bool matches(const Analysis &a, int pid, const std::string &q) {
    if (q.empty())
        return true;
    const auto &p = a.snap.procs.at(pid).info;
    if (std::to_string(pid) == q || lower(std::string(p.exeName())).find(q) != std::string::npos ||
        lower(p.comm).find(q) != std::string::npos || lower(p.commandLine()).find(q) != std::string::npos)
        return true;
    if (auto it = a.ports.find(pid); it != a.ports.end())
        for (auto port : it->second)
            if (std::to_string(port) == q)
                return true;
    return false;
}

std::string portsText(const std::vector<std::uint16_t> &ports) {
    if (ports.empty())
        return {};
    std::string list;
    for (std::size_t i = 0; i < ports.size() && i < 3; ++i)
        list += (i ? ", " : "") + std::to_string(ports[i]);
    if (ports.size() <= 3)
        return "端口 " + list;
    return "端口 " + list + " 等 " + std::to_string(ports.size()) + " 个";
}

std::vector<GroupModel> build(const Analysis &a, Mode mode, const std::string &q) {
    std::vector<GroupModel> out;
    if (mode == Mode::Flat) {
        GroupModel m;
        for (const auto &[pid, p] : a.snap.procs)
            if (matches(a, pid, q))
                m.pids.push_back(pid);
        std::stable_sort(m.pids.begin(), m.pids.end(),
                         [&](int x, int y) { return a.snap.procs.at(x).memBytes() > a.snap.procs.at(y).memBytes(); });
        if (m.pids.size() > kMaxFlat)
            m.pids.resize(kMaxFlat);
        for (int pid : m.pids) {
            m.mem += a.snap.procs.at(pid).memBytes();
            m.cpu += cpuOf(a, pid);
        }
        m.key = "flat";
        m.name = "全部进程";
        m.sub = std::to_string(m.pids.size()) + " 个进程";
        out.push_back(std::move(m));
        return out;
    }
    if (mode == Mode::Origin) {
        for (const auto &g : a.groups)
            if (shown(a, g, q))
                if (auto m = model(a, "o/" + g.id, shares::groupLabel(a, g), {&g}, q))
                    out.push_back(std::move(*m));
    } else {
        std::vector<std::pair<std::string, std::vector<const origin::Group *>>> byLabel;
        for (const auto &g : a.groups) {
            auto label = shares::groupLabel(a, g);
            auto it = std::find_if(byLabel.begin(), byLabel.end(), [&](auto &e) { return e.first == label; });
            if (it == byLabel.end())
                byLabel.push_back({label, {&g}});
            else
                it->second.push_back(&g);
        }
        for (auto &[label, gs] : byLabel)
            if (std::any_of(gs.begin(), gs.end(), [&](auto *g) { return shown(a, *g, q); }))
                if (auto m = model(a, "a/" + label, label, gs, q))
                    out.push_back(std::move(*m));
    }
    std::stable_sort(out.begin(), out.end(), [](const GroupModel &x, const GroupModel &y) { return x.mem > y.mem; });
    if (out.size() > kMaxGroups)
        out.resize(kMaxGroups);
    return out;
}

std::string hm(double secs) {
    auto s = secs > 0 ? std::uint64_t(secs) : 0;
    char buf[32];
    if (s < 86400)
        std::snprintf(buf, sizeof buf, "%llu:%02llu", (unsigned long long)(s / 3600), (unsigned long long)(s % 3600 / 60));
    else
        std::snprintf(buf, sizeof buf, "%llu 天", (unsigned long long)(s / 86400));
    return buf;
}

} // namespace hx::procs
