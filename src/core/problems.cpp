#include "core/problems.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <unordered_map>

#include "core/format.h"
#include "core/json.h"

namespace hx::problems {

using format::bytes;
using origin::Attribution;

std::string_view title(Kind k) {
    switch (k) {
    case Kind::IdleHeavy: return "闲着却占内存";
    case Kind::Duplicate: return "重复运行";
    case Kind::SustainedCpu: return "一直在吃 CPU";
    case Kind::Crashes: return "反复崩溃";
    }
    return {};
}

std::string_view key(Kind k) {
    switch (k) {
    case Kind::IdleHeavy: return "idle_heavy";
    case Kind::Duplicate: return "duplicate";
    case Kind::SustainedCpu: return "sustained_cpu";
    case Kind::Crashes: return "crashes";
    }
    return {};
}

std::string signalName(long long sig) {
    switch (sig) {
    case 4: return "SIGILL";
    case 5: return "SIGTRAP";
    case 6: return "SIGABRT";
    case 7: return "SIGBUS";
    case 8: return "SIGFPE";
    case 11: return "SIGSEGV";
    case 31: return "SIGSYS";
    }
    return "信号 " + std::to_string(sig);
}

void Problem::write(json::Writer &w) const {
    w.beginObject()
        .field("kind", key(kind))
        .field("name", name)
        .field("count", count)
        .field("summary", summary)
        .field("source", source)
        .field("workspace", workspace)
        .field("rss_bytes", rssBytes)
        .field("swap_bytes", swapBytes)
        .field("runtime_secs", runtimeSecs)
        .field("cpu_percent", cpuPercent)
        .field("recommendation", recommendation)
        .key("safety");
    if (safety)
        w.value(rules::key(*safety));
    else
        w.null();
    w.field("end_pids", endPids).endObject();
}

namespace {

std::string nameOf(const Proc &p, const Attribution &a) {
    return a.rule ? std::string(a.rule->title) : std::string(p.info.exeName());
}

std::pair<std::string, std::optional<rules::Safety>> advice(const Attribution &a) {
    if (a.rule)
        return {std::string(rules::label(a.rule->safety)) + ": " + std::string(a.rule->advice), a.rule->safety};
    return {"不认识这个程序, 看命令行确认后再决定", std::nullopt};
}

bool isKeep(const Attribution &a) {
    return a.rule && a.rule->safety == rules::Safety::Keep;
}

// Memory of a desktop app the user opened is that app's business, and sources themselves are not leftovers
bool skipForMemory(const Attribution &a) {
    return isKeep(a) || a.isSource || a.source.kind == origin::SourceKind::App;
}

// Recent CPU share: the history window when it is long enough, else the lifetime average
std::optional<double> sustainedCpu(const Proc &p, const Thresholds &t) {
    if (p.cpuWindow && p.cpuWindow->secs >= t.cpuMinWindowSecs)
        return p.cpuWindow->share >= t.cpuMinShare ? std::optional(p.cpuWindow->share) : std::nullopt;
    bool hot = p.ageSecs >= t.cpuLifetimeMinAgeSecs && p.cpuLifetime >= t.cpuLifetimeMinShare &&
               (!p.cpuNow || *p.cpuNow >= t.cpuLifetimeMinShare / 2.0);
    return hot ? std::optional(p.cpuLifetime) : std::nullopt;
}

double recentCpu(const Proc &p) {
    if (p.cpuWindow)
        return p.cpuWindow->share;
    return p.cpuNow.value_or(p.cpuLifetime);
}

} // namespace

std::vector<Problem> detect(const Snapshot &snap, const std::map<int, Attribution> &attrs,
                            const std::vector<CrashGroup> &crashes) {
    const auto &t = kThresholds;
    std::vector<Problem> out;
    auto mine = [&](const Proc &p) { return p.info.uid == snap.ownUid && p.info.pid != snap.ownPid; };

    for (const auto &[pid, p] : snap.procs) {
        if (!mine(p))
            continue;
        const auto &a = attrs.at(pid);
        std::optional<double> recent = p.cpuWindow ? std::optional(p.cpuWindow->share) : p.cpuNow;
        if (p.memBytes() >= t.idleMinBytes && p.ageSecs >= t.idleMinAgeSecs && recent && *recent <= t.idleMaxCpu &&
            !skipForMemory(a)) {
            auto [rec, safety] = advice(a);
            Problem pr{Kind::IdleHeavy, nameOf(p, a)};
            pr.summary = "「" + nameOf(p, a) + "」几乎不用 CPU, 却占着 " + bytes(p.memBytes());
            pr.source = a.source.display();
            pr.workspace = a.workspace.display();
            pr.rssBytes = p.info.rssBytes;
            pr.swapBytes = p.info.swapBytes;
            pr.runtimeSecs = p.ageSecs;
            pr.cpuPercent = recent.value_or(0.0) * 100.0;
            pr.recommendation = rec;
            pr.safety = safety;
            pr.endPids = {pid};
            pr.pids = {pid};
            pr.why = {"占着 " + bytes(p.memBytes()) + " (内存 " + bytes(p.info.rssBytes) + " + 交换 " +
                          bytes(p.info.swapBytes) + "), 超过 " + bytes(t.idleMinBytes) + " 就算占得多",
                      (p.cpuWindow && p.cpuWindow->secs >= 1.0 ? "最近 " + format::duration(p.cpuWindow->secs)
                                                               : std::string("这一秒")) +
                          "只用了 " + format::cores(*recent * 100.0) + ", 不到 " + format::cores(t.idleMaxCpu * 100.0) +
                          " 就算闲着",
                      "已经运行 " + format::duration(p.ageSecs) + ", 超过 " + format::duration(t.idleMinAgeSecs) +
                          " 才会被提出来"};
            out.push_back(std::move(pr));
        }
    }

    std::vector<std::pair<std::pair<std::string, std::string>, std::vector<const Proc *>>> dups;
    std::map<std::pair<std::string, std::string>, size_t> dupIndex;
    for (const auto &[pid, p] : snap.procs) {
        if (!mine(p) || p.info.cmdline.empty() || skipForMemory(attrs.at(pid)))
            continue;
        if (auto pp = snap.procs.find(p.info.ppid); pp != snap.procs.end() && pp->second.info.cmdline == p.info.cmdline)
            continue;
        const auto &a = attrs.at(pid);
        std::string place = a.workspace.repoRoot ? *a.workspace.repoRoot : p.info.cwd.value_or("");
        auto k = std::make_pair(p.info.commandLine(), place);
        auto [it, fresh] = dupIndex.emplace(k, dups.size());
        if (fresh)
            dups.push_back({k, {}});
        dups[it->second].second.push_back(&p);
    }
    for (auto &[k, ps] : dups) {
        std::uint64_t total = 0;
        for (auto *p : ps)
            total += p->memBytes();
        if (ps.size() < 2 || total < t.dupMinTotalBytes)
            continue;
        // keep the newest, it is most likely the one in use
        std::stable_sort(ps.begin(), ps.end(), [](const Proc *a, const Proc *b) { return a->ageSecs < b->ageSecs; });
        const Proc &keep = *ps[0];
        const auto &a = attrs.at(keep.info.pid);
        auto [ruleAdvice, safety] = advice(a);
        Problem pr{Kind::Duplicate, nameOf(keep, a), ps.size()};
        pr.source = a.source.display();
        pr.workspace = a.workspace.display();
        pr.summary = "同一个「" + nameOf(keep, a) + "」在 " + (pr.workspace == "-" ? k.second : pr.workspace) +
                     " 开了 " + std::to_string(ps.size()) + " 份, 一共占 " + bytes(total);
        double cpu = 0;
        for (auto *p : ps) {
            pr.rssBytes += p->info.rssBytes;
            pr.swapBytes += p->info.swapBytes;
            cpu += recentCpu(*p);
        }
        pr.runtimeSecs = ps.back()->ageSecs;
        pr.cpuPercent = cpu * 100.0;
        pr.recommendation = "保留最新的一份 (pid " + std::to_string(keep.info.pid) + "), 结束其余 " +
                            std::to_string(ps.size() - 1) + " 份; " + ruleAdvice;
        pr.safety = safety;
        for (size_t i = 1; i < ps.size(); ++i)
            pr.endPids.push_back(ps[i]->info.pid);
        for (auto *p : ps)
            pr.pids.push_back(p->info.pid);
        pr.why = {"同一条命令行在 " + (pr.workspace == "-" ? k.second : pr.workspace) + " 开了 " +
                      std::to_string(ps.size()) + " 份, 两份以上就算重复",
                  "合计占 " + bytes(total) + ", 超过 " + bytes(t.dupMinTotalBytes) + " 才会被提出来",
                  "最新的一份 pid " + std::to_string(keep.info.pid) + " 已运行 " + format::duration(keep.ageSecs) +
                      ", 最早的已运行 " + format::duration(ps.back()->ageSecs)};
        out.push_back(std::move(pr));
    }

    for (const auto &[pid, p] : snap.procs) {
        if (pid == snap.ownPid)
            continue;
        auto share = sustainedCpu(p, t);
        if (!share)
            continue;
        const auto &a = attrs.at(pid);
        auto [rec, safety] = advice(a);
        std::string span = p.cpuWindow && p.cpuWindow->secs >= t.cpuMinWindowSecs
                               ? "最近 " + format::duration(p.cpuWindow->secs)
                               : std::string("启动以来");
        Problem pr{Kind::SustainedCpu, nameOf(p, a)};
        pr.summary = "「" + nameOf(p, a) + "」" + span + "平均用 " + format::cores(*share * 100.0);
        pr.source = a.source.display();
        pr.workspace = a.workspace.display();
        pr.rssBytes = p.info.rssBytes;
        pr.swapBytes = p.info.swapBytes;
        pr.runtimeSecs = p.ageSecs;
        pr.cpuPercent = *share * 100.0;
        pr.recommendation = rec;
        pr.safety = safety;
        if (p.info.uid == snap.ownUid && !isKeep(a))
            pr.endPids = {pid};
        pr.pids = {pid};
        bool windowed = p.cpuWindow && p.cpuWindow->secs >= t.cpuMinWindowSecs;
        pr.why = {windowed ? "最近 " + format::duration(p.cpuWindow->secs) + "平均用 " + format::cores(*share * 100.0) +
                                 ", 连续 " + format::duration(t.cpuMinWindowSecs) + "以上超过 " +
                                 format::cores(t.cpuMinShare * 100.0) + " 就算一直很忙"
                           : "启动 " + format::duration(p.ageSecs) + " 以来平均用 " + format::cores(*share * 100.0) +
                                 ", 超过 " + format::cores(t.cpuLifetimeMinShare * 100.0) + " 就算一直很忙",
                  "这一秒用了 " + format::cores(p.cpuNow.value_or(0.0) * 100.0) + ", 占内存 " + bytes(p.memBytes())};
        if (p.info.uid != snap.ownUid)
            pr.why.push_back("不是你的进程, 这里不提供结束");
        out.push_back(std::move(pr));
    }

    for (const auto &c : crashes) {
        if (c.count < t.crashMinCount)
            continue;
        auto slash = c.exe.rfind('/');
        std::string name = slash == std::string::npos ? c.exe : c.exe.substr(slash + 1);
        Problem pr{Kind::Crashes, name, c.count};
        pr.summary = name + " 最近 24 小时崩溃了 " + std::to_string(c.count) + " 次";
        pr.source = "-";
        pr.workspace = c.exe;
        pr.recommendation =
            "最后一次信号 " + std::to_string(c.lastSignal) + " · coredumpctl info " + std::to_string(c.lastPid);
        pr.why = {"最近 24 小时 coredump 记了 " + std::to_string(c.count) + " 次崩溃, " +
                      std::to_string(t.crashMinCount) + " 次以上才会被提出来",
                  "最后一次是 pid " + std::to_string(c.lastPid) + ", 被 " + signalName(c.lastSignal) + " 结束",
                  "程序 " + c.exe};
        out.push_back(std::move(pr));
    }

    std::stable_sort(out.begin(), out.end(), [](const Problem &a, const Problem &b) {
        auto ma = a.rssBytes + a.swapBytes, mb = b.rssBytes + b.swapBytes;
        if (ma != mb)
            return ma > mb;
        return a.cpuPercent > b.cpuPercent;
    });
    return out;
}

std::vector<CrashGroup> readCrashes() {
    FILE *f = ::popen("coredumpctl --json=short --no-pager --since=-24h 2>/dev/null", "r");
    if (!f)
        return {};
    std::string text;
    char buf[8192];
    size_t n;
    while ((n = std::fread(buf, 1, sizeof buf, f)) > 0)
        text.append(buf, n);
    ::pclose(f);
    return parseCrashes(text);
}

std::vector<CrashGroup> parseCrashes(std::string_view json) {
    auto doc = QJsonDocument::fromJson(QByteArray(json.data(), qsizetype(json.size())));
    if (!doc.isArray())
        return {};
    std::map<std::string, CrashGroup> byExe;
    for (const auto &v : doc.array()) {
        auto row = v.toObject();
        auto exe = row.value("exe");
        if (!exe.isString())
            continue;
        auto e = exe.toString().toStdString();
        auto &g = byExe[e];
        g.exe = e;
        g.count += 1;
        g.lastPid = row.value("pid").isDouble() ? row.value("pid").toInteger() : 0;
        g.lastSignal = row.value("sig").isDouble() ? row.value("sig").toInteger() : 0;
    }
    std::vector<CrashGroup> out;
    for (auto &[k, g] : byExe)
        out.push_back(std::move(g));
    std::stable_sort(out.begin(), out.end(),
                     [](const CrashGroup &a, const CrashGroup &b) { return a.count > b.count; });
    return out;
}

} // namespace hx::problems
