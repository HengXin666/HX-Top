// End processes: SIGTERM, wait, then SIGKILL whatever is left
#pragma once

#include <chrono>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace hx::json {
class Writer;
}

namespace hx::kill {

struct Target {
    int pid;
    // Start time from /proc/pid/stat, so a reused pid is never signalled
    std::uint64_t startTicks;
};

struct EndReport {
    std::vector<int> ended;  // exited after SIGTERM
    std::vector<int> killed; // needed SIGKILL
    std::vector<int> gone;   // already gone before we signalled it
    std::vector<std::pair<int, std::string>> failed;
    bool ok() const { return failed.empty(); }
    void write(json::Writer &w) const;
};

EndReport end(const std::vector<Target> &targets, std::chrono::milliseconds grace);

} // namespace hx::kill
