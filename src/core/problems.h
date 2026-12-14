// Turns a snapshot into the short list of things worth handling
#pragma once

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/collector.h"
#include "core/origin.h"

namespace hx::json {
class Writer;
}

namespace hx::problems {

struct Thresholds {
    std::uint64_t idleMinBytes = 256ull << 20;
    double idleMaxCpu = 0.01;
    double idleMinAgeSecs = 600.0;
    std::uint64_t dupMinTotalBytes = 64ull << 20;
    double cpuMinShare = 0.8;
    double cpuMinWindowSecs = 120.0;
    double cpuLifetimeMinShare = 0.5;
    double cpuLifetimeMinAgeSecs = 180.0;
    std::size_t crashMinCount = 2;
};
inline constexpr Thresholds kThresholds{};

enum class Kind { IdleHeavy, Duplicate, SustainedCpu, Crashes };
std::string_view title(Kind k);
std::string_view key(Kind k);
// "SIGSEGV" for 11, else "信号 N"
std::string signalName(long long sig);

struct Problem {
    Kind kind;
    // The program, by rule title or executable name
    std::string name;
    // Copies for duplicates, crashes for crash groups, else 1
    std::size_t count = 1;
    std::string summary;
    std::string source;
    std::string workspace;
    std::uint64_t rssBytes = 0;
    std::uint64_t swapBytes = 0;
    double runtimeSecs = 0;
    double cpuPercent = 0;
    std::string recommendation;
    std::optional<rules::Safety> safety;
    // Processes the action button ends; empty when there is nothing to end
    std::vector<int> endPids;
    // Every process the problem is about, the one to look at first; empty for crash groups
    std::vector<int> pids;
    // Why it was flagged, one line per check: the measured value and the threshold it crossed (not in the CLI JSON)
    std::vector<std::string> why;
    void write(json::Writer &w) const;
};

struct CrashGroup {
    std::string exe;
    std::size_t count = 0;
    long long lastPid = 0;
    long long lastSignal = 0;
};

std::vector<Problem> detect(const Snapshot &snap, const std::map<int, origin::Attribution> &attrs,
                            const std::vector<CrashGroup> &crashes);
// Runs coredumpctl once; only when the problems view or the CLI asks for it
std::vector<CrashGroup> readCrashes();
std::vector<CrashGroup> parseCrashes(std::string_view json);

} // namespace hx::problems
