// `snapshot`, `problems`, `explain` and `kill-group`: the process commands of the CLI
#include <chrono>
#include <cstdio>
#include <thread>

#include "core/cli.h"
#include "core/problems.h"
#include "core/views.h"

namespace hx::cli {
namespace {

// Two samples sample_ms apart, so per-process CPU is a real rate
Analysis analyze(long long sampleMs) {
    Collector c;
    if (sampleMs > 0) {
        c.sample();
        std::this_thread::sleep_for(std::chrono::milliseconds(sampleMs));
    }
    origin::RepoCache repos;
    return Analysis::build(c.sample(), repos);
}

} // namespace

int runSnapshot(Args args, bool) {
    auto ms = opt(args, "--sample-ms", 500);
    auto a = analyze(ms);
    json::Writer w;
    w.beginObject().field("schema", views::kSchema).field("sample_ms", ms).key("processes").beginArray();
    for (const auto &[pid, p] : a.snap.procs)
        views::writeProcess(w, a, pid);
    w.endArray().key("groups").beginArray();
    for (const auto &g : a.groups)
        views::writeGroup(w, a, g);
    w.endArray().endObject();
    return print(w.str());
}

int runProblems(Args args, bool) {
    auto ms = opt(args, "--sample-ms", 1000);
    auto a = analyze(ms);
    auto found = problems::detect(a.snap, a.attrs, problems::readCrashes());
    json::Writer w;
    w.beginObject().field("schema", views::kSchema).field("sample_ms", ms).key("problems").beginArray();
    for (const auto &p : found)
        p.write(w);
    w.endArray().endObject();
    return print(w.str());
}

int runExplain(Args args, bool) {
    int pid = 0;
    try {
        if (args.empty())
            throw 0;
        size_t used = 0;
        pid = std::stoi(args[0], &used);
        if (used != args[0].size())
            throw 0;
    } catch (...) {
        throw UsageError("explain needs a pid");
    }
    auto a = analyze(500);
    if (!a.snap.procs.contains(pid)) {
        std::fprintf(stderr, "hx-top: no process %d\n", pid);
        return 4;
    }
    const auto &attr = a.attrs.at(pid);
    json::Writer w;
    w.beginObject().field("schema", views::kSchema).key("process");
    views::writeProcess(w, a, pid);
    w.field("summary", views::explainSummary(a, pid)).key("parents").beginArray();
    for (int ppid : attr.chain) {
        auto it = a.snap.procs.find(ppid);
        if (it == a.snap.procs.end())
            continue;
        const auto &info = it->second.info;
        w.beginObject()
            .field("pid", info.pid)
            .field("name", info.exeName())
            .field("cmdline", info.commandLine())
            .endObject();
    }
    w.endArray().key("group");
    auto g = std::find_if(a.groups.begin(), a.groups.end(), [&](const auto &g) { return g.id == attr.groupId; });
    if (g == a.groups.end())
        w.null();
    else
        views::writeGroup(w, a, *g);
    w.endObject();
    return print(w.str());
}

int runKillGroup(Args args, bool) {
    if (args.empty())
        throw UsageError("kill-group needs a group id");
    const std::string &id = args[0];
    auto grace = opt(args, "--grace-secs", 5);
    bool dryRun = has(args, "--dry-run");
    auto a = analyze(0);
    auto g = std::find_if(a.groups.begin(), a.groups.end(), [&](const auto &g) { return g.id == id; });
    if (g == a.groups.end()) {
        std::fprintf(stderr, "hx-top: no group %s; run `hx-top --json snapshot` for current ids\n", id.c_str());
        return 4;
    }
    auto targets = a.groupTargets(*g);
    kill::EndReport report;
    if (!dryRun)
        report = kill::end(targets, std::chrono::seconds(grace));
    json::Writer w;
    w.beginObject()
        .field("schema", views::kSchema)
        .field("group_id", id)
        .field("dry_run", dryRun)
        .key("targets")
        .beginArray();
    for (const auto &t : targets)
        w.value(t.pid);
    w.endArray().key("skipped").beginArray();
    for (int pid : g->pids)
        if (auto why = a.protectedReason(pid); !why.empty())
            w.beginArray().value(pid).value(why).endArray();
    w.endArray().key("report");
    report.write(w);
    w.endObject();
    print(w.str());
    return report.ok() ? 0 : 1;
}

} // namespace hx::cli
