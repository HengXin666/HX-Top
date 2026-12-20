// Who writes the history: the GUI's Recorder on its gather thread, or one `hx-top record` run when no GUI holds
// the writer lock
#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>

#include "core/history/history.h"

namespace hx::history {

inline constexpr int kPeriodicSecs = 60;
inline constexpr int kSpikeGapSecs = 30;
// below this a CPU tick (10 ms) is a visible share of the interval
inline constexpr int kMinRecordSecs = 5;

// An exclusive flock on <dir>/writer.lock; -1 when another writer holds it
int lockWriter(const std::filesystem::path &dir);
void unlockWriter(int fd);

class Recorder {
public:
    explicit Recorder(std::filesystem::path dir);
    ~Recorder();
    Recorder(const Recorder &) = delete;
    Recorder &operator=(const Recorder &) = delete;

    // false while another HX-Top window records (it holds the writer lock)
    bool writing() const { return lock_ >= 0; }
    // One gather tick: busy is the fraction of all threads busy. Closes a minute bucket at each minute boundary,
    // reads /proc every kPeriodicSecs, and right away when busy reaches spikeAt (at most every kSpikeGapSecs)
    void tick(std::int64_t nowMs, double busy, int threads, std::uint64_t memUsed, std::uint64_t memTotal,
              double spikeAt);

private:
    void snapshot(std::int64_t nowMs, Why why);
    // appends the open minute as a bucket and empties it
    void closeMinute();

    std::filesystem::path dir_;
    int lock_ = -1;
    std::optional<Reading> prev_;
    std::int64_t lastSnapMs_ = 0, lastSpikeMs_ = 0, lastTryMs_ = 0;
    // the open minute
    std::int64_t minute_ = -1, firstMs_ = 0, lastMs_ = 0;
    int n_ = 0, threads_ = 0;
    double cpuSum_ = 0, cpuMax_ = 0, memSum_ = 0, memMax_ = 0;
    std::uint64_t memTotal_ = 0;
};

struct RecordResult {
    bool wrote = false;
    // another writer (a running HX-Top) holds the lock: only the tick baseline was updated
    bool skipped = false;
    // first run or a lost state file: there is nothing to compare with yet
    bool primed = false;
    // run within kMinRecordSecs of the last one: nothing written, the older baseline kept
    bool tooSoon = false;
    std::optional<Snapshot> snapshot;
};

// One `hx-top record` run: reads /proc, compares with <dir>/record.state from the previous run, appends a bucket
// and a snapshot, saves the new state
RecordResult recordOnce(const std::filesystem::path &dir, std::int64_t nowMs);

} // namespace hx::history
