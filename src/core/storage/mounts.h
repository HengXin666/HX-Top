// Real mounted filesystems and their usage, read from /proc/self/mounts and statvfs
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <tuple>
#include <vector>

namespace hx::json {
class Writer;
}

namespace hx::storage {

struct Filesystem {
    std::string device, mount, fsType;
    std::uint64_t total = 0, used = 0, avail = 0;

    double usedFraction() const { return total == 0 ? 0.0 : double(used) / double(total); }
    // above 90 % the page shows the bar in red
    bool isFull() const { return usedFraction() > 0.9; }
    // where the system lives (root, boot, home, usr, var, opt); everything else is a data disk
    bool isSystem() const;
    void write(json::Writer &w) const;
    bool operator==(const Filesystem &) const = default;
};

// the filesystem holding path: the longest mount that is a prefix of it
const Filesystem *containing(const std::vector<Filesystem> &list, const std::string &path);
struct StatVfs {
    std::uint64_t total, used, avail;
};
std::optional<StatVfs> statvfs(const std::string &path);
// one entry per device; a btrfs volume mounted several times keeps its shortest mount point
std::vector<std::tuple<std::string, std::string, std::string>> parseMounts(const std::string &text);
std::vector<Filesystem> listFilesystems();
void writeFilesystems(json::Writer &w, const std::vector<Filesystem> &list);
// used fraction over the partitions of one block device (nvme0n1 -> /dev/nvme0n1p2 ...)
std::optional<double> deviceUsedFraction(const std::vector<Filesystem> &fs, const std::string &blockDevice);

} // namespace hx::storage
