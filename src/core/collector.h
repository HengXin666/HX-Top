// Samples /proc into snapshots and keeps a short CPU history per process
#pragma once

#include <chrono>
#include <deque>
#include <map>
#include <optional>
#include <unordered_map>

#include "core/procfs.h"

namespace hx {

// How far back the CPU history reaches
inline constexpr double kHistorySecs = 300.0;

struct CpuWindow {
    double share;
    double secs;
};

struct Proc {
    procfs::ProcInfo info;
    double ageSecs = 0;
    // Share of one core since the previous sample, none on the first sample
    std::optional<double> cpuNow;
    // Share of one core across the kept history and how many seconds it covers
    std::optional<CpuWindow> cpuWindow;
    // Share of one core over the whole lifetime
    double cpuLifetime = 0;

    std::uint64_t memBytes() const { return info.rssBytes + info.swapBytes; }
};

struct Snapshot {
    std::map<int, Proc> procs;
    std::uint32_t ownUid = 0;
    int ownPid = 0;
};

class Collector {
public:
    Collector();
    Snapshot sample();

private:
    struct Cached {
        std::uint64_t startTicks;
        std::string comm;
        std::vector<std::string> cmdline;
        std::string cgroup;
        std::deque<std::pair<double, std::uint64_t>> history;
    };
    static Cached read(int pid, std::uint64_t startTicks, const std::string &comm);

    std::chrono::steady_clock::time_point epoch_;
    double hz_;
    std::unordered_map<int, Cached> cache_;
};

} // namespace hx
