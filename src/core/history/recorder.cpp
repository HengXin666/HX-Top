#include "core/history/recorder.h"

#include <algorithm>
#include <fcntl.h>
#include <fstream>
#include <sstream>
#include <sys/file.h>
#include <system_error>
#include <unistd.h>

#include "core/procfs.h"

namespace fs = std::filesystem;

namespace hx::history {

namespace {

constexpr const char *kState = "record.state";

std::uint64_t pageSize() {
    return std::uint64_t(::sysconf(_SC_PAGESIZE));
}

std::optional<Reading> loadState(const fs::path &dir) {
    std::ifstream in(dir / kState);
    if (!in)
        return std::nullopt;
    std::stringstream ss;
    ss << in.rdbuf();
    return deserialize(ss.str());
}

void saveState(const fs::path &dir, const Reading &r) {
    auto tmp = dir / (std::string(kState) + ".tmp");
    {
        std::ofstream out(tmp, std::ios::trunc);
        out << serialize(r);
    }
    std::error_code ec;
    fs::rename(tmp, dir / kState, ec);
}

} // namespace

int lockWriter(const fs::path &dir) {
    std::error_code ec;
    fs::create_directories(dir, ec);
    int fd = ::open((dir / "writer.lock").c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0644);
    if (fd < 0)
        return -1;
    if (::flock(fd, LOCK_EX | LOCK_NB) != 0) {
        ::close(fd);
        return -1;
    }
    return fd;
}

void unlockWriter(int fd) {
    if (fd >= 0)
        ::close(fd);
}

Recorder::Recorder(fs::path dir) : dir_(std::move(dir)), lock_(lockWriter(dir_)) {}

Recorder::~Recorder() {
    // closing the window mid-minute keeps what that minute saw
    if (lock_ >= 0 && n_ > 0) {
        try {
            closeMinute();
        } catch (...) {
        }
    }
    unlockWriter(lock_);
}

void Recorder::closeMinute() {
    const double gap = n_ > 1 ? double(lastMs_ - firstMs_) / 1000.0 / (n_ - 1) : 1.0;
    Bucket b;
    b.t = lastMs_ / 1000;
    b.secs = std::min(60.0, double(lastMs_ - firstMs_) / 1000.0 + gap);
    b.cpuAvg = cpuSum_ / n_;
    b.cpuMax = cpuMax_;
    b.memAvg = memSum_ / n_;
    b.memMax = memMax_;
    b.threads = threads_;
    b.memTotal = memTotal_;
    append(dir_, b);
    n_ = 0;
}

void Recorder::tick(std::int64_t nowMs, double busy, int threads, std::uint64_t memUsed, std::uint64_t memTotal,
                    double spikeAt) {
    if (lock_ < 0) {
        // the other window may have closed: try again once a minute
        if (nowMs - lastTryMs_ < kPeriodicSecs * 1000)
            return;
        lastTryMs_ = nowMs;
        lock_ = lockWriter(dir_);
        if (lock_ < 0)
            return;
    }
    const std::int64_t minute = nowMs / 60000;
    if (minute != minute_ && n_ > 0)
        closeMinute();
    if (n_ == 0) {
        minute_ = minute;
        firstMs_ = nowMs;
        cpuSum_ = cpuMax_ = memSum_ = memMax_ = 0;
    }
    const double cores = busy * threads;
    ++n_;
    lastMs_ = nowMs;
    cpuSum_ += cores;
    cpuMax_ = std::max(cpuMax_, cores);
    memSum_ += double(memUsed);
    memMax_ = std::max(memMax_, double(memUsed));
    threads_ = threads;
    memTotal_ = memTotal;

    if (busy >= spikeAt && prev_ && nowMs - lastSpikeMs_ >= kSpikeGapSecs * 1000 && nowMs - prev_->tMs >= 1000) {
        lastSpikeMs_ = nowMs;
        snapshot(nowMs, Why::Spike);
    } else if (!prev_ || nowMs - lastSnapMs_ >= kPeriodicSecs * 1000) {
        snapshot(nowMs, Why::Periodic);
    }
}

void Recorder::snapshot(std::int64_t nowMs, Why why) {
    auto now = readNow(nowMs);
    if (prev_) {
        append(dir_, diff(*prev_, now, why, "app", procfs::clockTicks(), pageSize(), procDetails));
        compactIfDue(dir_, nowMs / 1000);
    }
    lastSnapMs_ = nowMs;
    prev_ = std::move(now);
}

RecordResult recordOnce(const fs::path &dir, std::int64_t nowMs) {
    RecordResult res;
    auto now = readNow(nowMs);
    // this short run is not what the user is looking for
    std::erase_if(now.procs, [self = ::getpid()](const ProcStat &p) { return p.pid == self; });
    auto prev = loadState(dir);
    int lock = lockWriter(dir);
    if (lock < 0) {
        res.skipped = true;
    } else if (prev && nowMs > prev->tMs && nowMs - prev->tMs < kMinRecordSecs * 1000 && prev->threads == now.threads) {
        res.tooSoon = true;
        unlockWriter(lock);
        return res;
    } else if (!prev || prev->tMs >= nowMs || prev->threads != now.threads) {
        res.primed = true;
    } else {
        auto snap = diff(*prev, now, Why::Periodic, "timer", procfs::clockTicks(), pageSize(), procDetails);
        // after a suspend or a long gap the average says little about any one minute: keep the snapshot
        // (who burned the most CPU seconds) but not a metric bucket
        if (snap.secs <= 10 * 60) {
            Bucket b;
            b.t = snap.t;
            b.secs = snap.secs;
            b.cpuAvg = b.cpuMax = snap.cpu;
            b.memAvg = b.memMax = double(snap.memUsed);
            b.threads = snap.threads;
            b.memTotal = snap.memTotal;
            append(dir, b);
        }
        append(dir, snap);
        compactIfDue(dir, nowMs / 1000);
        res.wrote = true;
        res.snapshot = std::move(snap);
    }
    saveState(dir, now);
    unlockWriter(lock);
    return res;
}

} // namespace hx::history
