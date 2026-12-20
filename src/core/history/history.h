// CPU and memory history plus Top snapshots kept on disk, so a past spike and the process behind it can be found
// later. Written by the GUI's gather thread while HX-Top runs and by `hx-top record` (a systemd user timer) while it
// is closed; read by `hx-top history` / `hx-top snapshots` and the 历史 page
#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace hx::history {

// CPU in busy cores, memory in bytes; avg and max over `secs` ending at `t` (unix seconds)
struct Bucket {
    std::int64_t t = 0;
    double secs = 0;
    double cpuAvg = 0, cpuMax = 0;
    double memAvg = 0, memMax = 0;
    int threads = 0;
    std::uint64_t memTotal = 0;
};

struct TopProc {
    int pid = 0, ppid = 0;
    std::string name, exe, cmd, user, parent;
    // busy cores averaged over the snapshot's interval
    double cpu = 0;
    std::uint64_t rss = 0;
};

enum class Why { Periodic, Spike };
std::string_view key(Why w);

// The processes that used the most CPU (and the largest by RSS) over the `secs` before `t`
struct Snapshot {
    std::int64_t t = 0;
    double secs = 0;
    Why why = Why::Periodic;
    std::string by; // "app" or "timer"
    double cpu = 0; // busy cores of the whole machine over the interval
    int threads = 0;
    std::uint64_t memUsed = 0, memTotal = 0;
    std::vector<TopProc> top;
};

// Retention: buckets 48 h at one minute, then 10-minute buckets up to 14 days; snapshots all for 6 h, then the
// hottest per 10 minutes up to 7 days; each file at most 4 MiB
struct Limits {
    std::int64_t fineBucketsSecs = 48 * 3600;
    std::int64_t keepBucketsSecs = 14 * 86400;
    std::int64_t coarseSecs = 600;
    std::int64_t fineSnapsSecs = 6 * 3600;
    std::int64_t keepSnapsSecs = 7 * 86400;
    std::size_t maxFileBytes = 4u << 20;
};

inline constexpr int kTopByCpu = 10;
inline constexpr int kTopByRss = 5;
inline constexpr std::size_t kCmdChars = 200;

// $HX_TOP_STATE_DIR, else $XDG_STATE_HOME/hx-top, else ~/.local/state/hx-top
std::filesystem::path dir();

// JSON Lines, one record a line, keys in a fixed order
std::string toJson(const Bucket &b);
std::string toJson(const Snapshot &s);
std::optional<Bucket> parseBucket(std::string_view line);
std::optional<Snapshot> parseSnapshot(std::string_view line);

// Records with since <= t <= until, oldest first; a torn last line is skipped
std::vector<Bucket> readBuckets(const std::filesystem::path &dir, std::int64_t since, std::int64_t until);
std::vector<Snapshot> readSnapshots(const std::filesystem::path &dir, std::int64_t since, std::int64_t until);
void append(const std::filesystem::path &dir, const Bucket &b);
void append(const std::filesystem::path &dir, const Snapshot &s);

// Pure retention, as described at Limits
std::vector<Bucket> compact(std::vector<Bucket> buckets, std::int64_t now, const Limits &lim = {});
std::vector<Snapshot> compact(std::vector<Snapshot> snaps, std::int64_t now, const Limits &lim = {});
// Rewrites both files (temp file + rename) when an hour has passed since the last compaction or a file is over
// the limit; true when it did
bool compactIfDue(const std::filesystem::path &dir, std::int64_t now, const Limits &lim = {});

// One reading of /proc: CPU and memory totals and every process's CPU ticks and RSS
struct ProcStat {
    int pid = 0, ppid = 0;
    std::uint64_t start = 0, ticks = 0, rssPages = 0;
    std::string comm;
};
struct Reading {
    std::int64_t tMs = 0;
    std::uint64_t cpuTotal = 0, cpuIdle = 0;
    int threads = 0;
    std::uint64_t memTotal = 0, memAvail = 0;
    std::vector<ProcStat> procs; // sorted by pid
};
Reading readNow(std::int64_t tMs);
// The state file `hx-top record` keeps between runs: totals and each pid's start and ticks
std::string serialize(const Reading &r);
std::optional<Reading> deserialize(std::string_view text);

// What the picked processes look like beyond /proc/<pid>/stat: user, exe and command line
struct Details {
    std::string user, exe, cmd;
    // argv[0], whole; the name shown is its basename (comm is often a thread name such as MainThread)
    std::string argv0;
};
using DetailsFn = std::function<Details(int pid)>;
Details procDetails(int pid);

// The snapshot over prev -> now: CPU per process from the tick difference (so a burst between the two readings
// counts in full), the kTopByCpu busiest plus the kTopByRss largest not already listed
Snapshot diff(const Reading &prev, const Reading &now, Why why, std::string_view by, double hz, std::uint64_t pageSize,
              const DetailsFn &details);
// Busy cores between two readings
double busyCores(const Reading &prev, const Reading &now);

} // namespace hx::history
