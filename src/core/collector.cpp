#include "core/collector.h"

#include <algorithm>
#include <unistd.h>

namespace hx {

Collector::Collector() : epoch_(std::chrono::steady_clock::now()), hz_(procfs::clockTicks()) {}

Collector::Cached Collector::read(int pid, std::uint64_t startTicks, const std::string &comm) {
    return Cached{startTicks, comm, procfs::readCmdline(pid), procfs::readCgroup(pid), {}};
}

Snapshot Collector::sample() {
    double now = std::chrono::duration<double>(std::chrono::steady_clock::now() - epoch_).count();
    double uptime = procfs::uptimeSecs();
    Snapshot snap;
    for (int pid : procfs::listPids()) {
        auto stat = procfs::readStat(pid);
        if (!stat)
            continue;
        // kernel threads have no user-space origin worth showing
        if (pid == 2 || stat->ppid == 2)
            continue;
        auto status = procfs::readStatus(pid);
        if (!status)
            continue;

        auto it = cache_.find(pid);
        if (it == cache_.end()) {
            it = cache_.emplace(pid, read(pid, stat->startTicks, stat->comm)).first;
        } else if (it->second.startTicks != stat->startTicks || it->second.comm != stat->comm) {
            // exec changes comm but keeps the pid, so the cached cmdline is stale
            it->second = read(pid, stat->startTicks, stat->comm);
        }
        auto &c = it->second;

        std::optional<double> cpuNow;
        if (!c.history.empty() && now > c.history.back().first) {
            auto [t, ticks] = c.history.back();
            cpuNow = double(stat->cpuTicks > ticks ? stat->cpuTicks - ticks : 0) / hz_ / (now - t);
        }
        c.history.emplace_back(now, stat->cpuTicks);
        while (!c.history.empty() && now - c.history.front().first > kHistorySecs)
            c.history.pop_front();
        std::optional<CpuWindow> window;
        if (!c.history.empty()) {
            auto [t0, c0] = c.history.front();
            auto [t1, c1] = c.history.back();
            if (t1 > t0)
                window = CpuWindow{double(c1 > c0 ? c1 - c0 : 0) / hz_ / (t1 - t0), t1 - t0};
        }

        double age = std::max(uptime - double(stat->startTicks) / hz_, 0.0);
        double lifetime = age > 1.0 ? double(stat->cpuTicks) / hz_ / age : 0.0;

        Proc p;
        p.info.pid = pid;
        p.info.ppid = stat->ppid;
        p.info.uid = status->uid;
        p.info.comm = std::move(stat->comm);
        p.info.cmdline = c.cmdline;
        p.info.cwd = procfs::readCwd(pid);
        p.info.cgroup = c.cgroup;
        p.info.state = stat->state;
        p.info.rssBytes = status->rss;
        p.info.swapBytes = status->swap;
        p.info.cpuTicks = stat->cpuTicks;
        p.info.startTicks = stat->startTicks;
        p.ageSecs = age;
        p.cpuNow = cpuNow;
        p.cpuWindow = window;
        p.cpuLifetime = lifetime;
        snap.procs.emplace(pid, std::move(p));
    }
    std::erase_if(cache_, [&](const auto &kv) { return !snap.procs.contains(kv.first); });
    snap.ownUid = procfs::ownUid();
    snap.ownPid = ::getpid();
    return snap;
}

} // namespace hx
