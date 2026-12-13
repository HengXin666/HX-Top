#include "core/views.h"

#include "core/format.h"

namespace hx::views {

void writeSource(json::Writer &w, const origin::Source &s) {
    w.beginObject().field("kind", origin::key(s.kind)).field("name", s.name).field("pid", s.pid).endObject();
}

static void optPath(json::Writer &w, std::string_view k, const std::optional<std::string> &p) {
    w.key(k);
    if (p)
        w.value(format::lossy(*p));
    else
        w.null();
}

void writeWorkspace(json::Writer &w, const origin::Workspace &ws) {
    w.beginObject();
    optPath(w, "project", ws.project);
    w.field("worktree", ws.worktree);
    optPath(w, "repo_root", ws.repoRoot);
    w.endObject();
}

void writeRule(json::Writer &w, const rules::Rule *r) {
    if (!r) {
        w.null();
        return;
    }
    w.beginObject()
        .field("id", r->id)
        .field("title", r->title)
        .field("what", r->what)
        .field("safety", rules::key(r->safety))
        .field("advice", r->advice)
        .endObject();
}

void writeProcess(json::Writer &w, const Analysis &a, int pid) {
    const auto &p = a.snap.procs.at(pid);
    const auto &attr = a.attrs.at(pid);
    std::vector<std::uint16_t> ports;
    if (auto it = a.ports.find(pid); it != a.ports.end())
        ports = it->second;
    w.beginObject()
        .field("pid", pid)
        .field("ppid", p.info.ppid)
        .field("uid", p.info.uid)
        .field("name", p.info.exeName())
        .field("cmdline", p.info.commandLine());
    optPath(w, "cwd", p.info.cwd);
    w.field("state", std::string(1, p.info.state))
        .field("rss_bytes", p.info.rssBytes)
        .field("swap_bytes", p.info.swapBytes)
        .key("cpu_percent");
    if (p.cpuNow)
        w.value(*p.cpuNow * 100.0);
    else
        w.null();
    w.field("cpu_lifetime_percent", p.cpuLifetime * 100.0)
        .field("age_secs", p.ageSecs)
        .key("ports")
        .beginArray();
    for (auto port : ports)
        w.value(unsigned(port));
    w.endArray().key("rule");
    writeRule(w, rules::match(p.info));
    w.field("group_id", attr.groupId).key("source");
    writeSource(w, attr.source);
    w.key("workspace");
    writeWorkspace(w, attr.workspace);
    w.endObject();
}

std::string groupLabel(const origin::Group &g) { return g.source.display() + " · " + g.workspace.display(); }

void writeGroup(json::Writer &w, const Analysis &a, const origin::Group &g) {
    w.beginObject().field("id", g.id).key("source");
    writeSource(w, g.source);
    w.key("workspace");
    writeWorkspace(w, g.workspace);
    w.field("label", groupLabel(g)).field("pids", g.pids).key("endable_pids").beginArray();
    for (const auto &t : a.groupTargets(g))
        w.value(t.pid);
    w.endArray()
        .field("rss_bytes", g.rssBytes)
        .field("swap_bytes", g.swapBytes)
        .field("cpu_percent", g.cpuPercent)
        .key("ports")
        .beginArray();
    for (auto port : a.groupPorts(g))
        w.value(unsigned(port));
    w.endArray().endObject();
}

std::string explainSummary(const Analysis &a, int pid) {
    const auto &p = a.snap.procs.at(pid);
    const auto &attr = a.attrs.at(pid);
    const auto *rule = rules::match(p.info);
    std::string what = rule ? "「" + std::string(rule->title) + "」: " + std::string(rule->what)
                            : "「" + std::string(p.info.exeName()) + "」: 规则表里还没有它";
    std::string s = "pid " + std::to_string(pid) + " 是" + what + "; 由" + attr.source.display() + "在 " +
                    attr.workspace.display() + " 启动; 占内存 " + format::bytes(p.info.rssBytes) + " + 交换 " +
                    format::bytes(p.info.swapBytes) + ", 已运行 " + format::duration(p.ageSecs);
    if (auto it = a.ports.find(pid); it != a.ports.end()) {
        s += "; 监听端口 ";
        for (size_t i = 0; i < it->second.size(); ++i)
            s += (i ? ", " : "") + std::to_string(it->second[i]);
    }
    if (rule)
        s += "; 能不能关: " + std::string(rules::label(rule->safety)) + ", " + std::string(rule->advice);
    return s;
}

} // namespace hx::views
