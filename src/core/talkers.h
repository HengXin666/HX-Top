// The programs moving the most TCP bytes right now, from kernel socket counters (sock_diag), no subprocesses
#pragma once

#include <QElapsedTimer>
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace hx::netchain {
class ProcMap;
}

namespace hx::talkers {

struct SocketBytes {
    std::uint64_t inode = 0;
    std::string name; // owning program
    std::uint64_t sent = 0, recv = 0;
};

struct Talker {
    std::string name;
    double rx = 0, tx = 0; // bytes per second
};

using Counters = std::map<std::uint64_t, std::pair<std::uint64_t, std::uint64_t>>;

// Rates per program between two samples, busiest first, idle ones dropped. A socket first seen now has no
// baseline and counts from the next sample; one with no `name` (owner not traced) keeps its baseline but counts
// for no program. `prev` becomes the current counters
std::vector<Talker> rates(const std::vector<SocketBytes> &now, Counters &prev, double secs);

class Sampler {
public:
    Sampler();
    ~Sampler();
    std::vector<Talker> sample();

private:
    std::unique_ptr<netchain::ProcMap> map_;
    Counters prev_;
    QElapsedTimer clock_;
};

} // namespace hx::talkers
