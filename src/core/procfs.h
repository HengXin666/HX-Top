// Per-process facts parsed out of /proc without spawning anything
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace hx::procfs {

struct ProcInfo {
    int pid = 0;
    int ppid = 0;
    std::uint32_t uid = 0;
    std::string comm;
    std::vector<std::string> cmdline;
    std::optional<std::string> cwd;
    std::string cgroup;
    char state = '?';
    std::uint64_t rssBytes = 0;
    std::uint64_t swapBytes = 0;
    std::uint64_t cpuTicks = 0;
    std::uint64_t startTicks = 0;

    // Basename of argv[0], else comm (truncated to 15 bytes by the kernel); Electron titles with spaces use comm
    std::string_view exeName() const;
    std::string commandLine() const;
    std::string joinedCmdline() const;
};

struct StatFields {
    std::string comm;
    char state;
    int ppid;
    std::uint64_t cpuTicks;
    std::uint64_t startTicks;
};

std::optional<StatFields> parseStat(std::string_view s);
std::optional<StatFields> readStat(int pid);
struct Status {
    std::uint32_t uid;
    std::uint64_t rss;
    std::uint64_t swap;
};
std::optional<Status> readStatus(int pid);
std::vector<std::string> readCmdline(int pid);
std::optional<std::string> readCwd(int pid);
// The cgroup v2 path, e.g. /user.slice/user-1000.slice/user@1000.service/app.slice/foo.service
std::string readCgroup(int pid);
std::vector<int> listPids();
double uptimeSecs();
double clockTicks();
std::uint32_t ownUid();
// True when pid still names the same process (guards against pid reuse)
bool isSameProcess(int pid, std::uint64_t startTicks);

} // namespace hx::procfs
