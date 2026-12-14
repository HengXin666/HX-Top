#include "core/shares.h"

#include <algorithm>

#include "core/paths.h"

namespace hx::shares {

std::string groupLabel(const Analysis &a, const origin::Group &g) {
    if (g.workspace.project) {
        auto project = paths::fileName(*g.workspace.project);
        if (!project.empty()) {
            if (g.workspace.worktree) {
                auto w = *g.workspace.worktree;
                auto slash = w.rfind('/');
                return project + " 工作树 " + (slash == std::string::npos ? w : w.substr(slash + 1));
            }
            return project;
        }
    }
    using K = origin::SourceKind;
    switch (g.source.kind) {
    case K::App:
    case K::Unit:
    case K::Agent:
    case K::Ide:
    case K::Terminal: return g.source.name;
    default: break;
    }
    int best = -1;
    std::uint64_t bestMem = 0;
    for (int pid : g.pids) {
        auto m = a.snap.procs.at(pid).memBytes();
        if (best < 0 || m >= bestMem) {
            best = pid;
            bestMem = m;
        }
    }
    if (best < 0)
        return g.source.name;
    const auto &attr = a.attrs.at(best);
    return attr.rule ? std::string(attr.rule->title) : std::string(a.snap.procs.at(best).info.exeName());
}

std::vector<std::pair<std::string, std::uint64_t>> groupShares(const Analysis &a) {
    struct M {
        std::string label;
        std::uint64_t bytes;
        int n;
    };
    std::vector<M> merged;
    for (const auto &g : a.groups) {
        auto label = groupLabel(a, g);
        auto bytes = g.rssBytes + g.swapBytes;
        auto it = std::find_if(merged.begin(), merged.end(), [&](const M &m) { return m.label == label; });
        if (it == merged.end())
            merged.push_back({label, bytes, 1});
        else {
            it->bytes += bytes;
            it->n += 1;
        }
    }
    std::stable_sort(merged.begin(), merged.end(), [](const M &x, const M &y) { return x.bytes > y.bytes; });
    std::vector<std::pair<std::string, std::uint64_t>> out;
    std::uint64_t other = 0;
    for (std::size_t i = 0; i < merged.size(); ++i) {
        if (i < kTopGroups)
            out.emplace_back(merged[i].n > 1 ? merged[i].label + " x" + std::to_string(merged[i].n) : merged[i].label,
                             merged[i].bytes);
        else
            other += merged[i].bytes;
    }
    out.emplace_back("其他", other);
    return out;
}

} // namespace hx::shares
