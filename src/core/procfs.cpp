#include "core/procfs.h"

#include <charconv>
#include <dirent.h>
#include <filesystem>
#include <unistd.h>

#include "core/format.h"

namespace hx::procfs {

using format::readFile;

std::string_view ProcInfo::exeName() const {
    if (!cmdline.empty() && cmdline[0].find(' ') == std::string::npos) {
        std::string_view a = cmdline[0];
        auto slash = a.rfind('/');
        auto base = slash == std::string_view::npos ? a : a.substr(slash + 1);
        if (!base.empty())
            return base;
    }
    return comm;
}

std::string ProcInfo::joinedCmdline() const {
    std::string out;
    for (size_t i = 0; i < cmdline.size(); ++i) {
        if (i)
            out += ' ';
        out += cmdline[i];
    }
    return out;
}

std::string ProcInfo::commandLine() const { return cmdline.empty() ? "[" + comm + "]" : joinedCmdline(); }

template <class T> static std::optional<T> num(std::string_view s) {
    T v{};
    auto [p, ec] = std::from_chars(s.data(), s.data() + s.size(), v);
    if (ec != std::errc() || p != s.data() + s.size())
        return std::nullopt;
    return v;
}

std::optional<StatFields> parseStat(std::string_view s) {
    auto open = s.find('(');
    auto close = s.rfind(')');
    if (open == std::string_view::npos || close == std::string_view::npos || close < open || close + 2 > s.size())
        return std::nullopt;
    std::string comm = format::lossy(s.substr(open + 1, close - open - 1));
    std::vector<std::string_view> rest;
    auto tail = s.substr(close + 2);
    size_t pos = 0;
    while (true) {
        auto sp = tail.find(' ', pos);
        rest.push_back(tail.substr(pos, sp == std::string_view::npos ? std::string_view::npos : sp - pos));
        if (sp == std::string_view::npos)
            break;
        pos = sp + 1;
    }
    // rest[0] is field 3 of proc_pid_stat(5)
    auto field = [&](size_t n) -> std::optional<std::string_view> {
        if (n - 3 < rest.size())
            return rest[n - 3];
        return std::nullopt;
    };
    auto st = field(3), pp = field(4), ut = field(14), stt = field(15), start = field(22);
    if (!st || st->empty() || !pp || !ut || !stt || !start)
        return std::nullopt;
    auto ppid = num<int>(*pp);
    auto u = num<std::uint64_t>(*ut), sy = num<std::uint64_t>(*stt), sta = num<std::uint64_t>(*start);
    if (!ppid || !u || !sy || !sta)
        return std::nullopt;
    return StatFields{std::move(comm), (*st)[0], *ppid, *u + *sy, *sta};
}

std::optional<StatFields> readStat(int pid) {
    auto s = readFile("/proc/" + std::to_string(pid) + "/stat");
    if (s.empty())
        return std::nullopt;
    return parseStat(s);
}

static std::uint64_t kib(std::string_view v) {
    auto w = format::splitWs(v);
    if (w.empty())
        return 0;
    return num<std::uint64_t>(w[0]).value_or(0) * 1024;
}

std::optional<Status> readStatus(int pid) {
    auto s = readFile("/proc/" + std::to_string(pid) + "/status");
    if (s.empty())
        return std::nullopt;
    Status out{0, 0, 0};
    std::string_view sv = s;
    size_t pos = 0;
    while (pos < sv.size()) {
        auto end = sv.find('\n', pos);
        auto line = sv.substr(pos, end == std::string_view::npos ? std::string_view::npos : end - pos);
        if (format::startsWith(line, "Uid:")) {
            auto w = format::splitWs(line.substr(4));
            auto uid = w.empty() ? std::nullopt : num<std::uint32_t>(w[0]);
            if (!uid)
                return std::nullopt;
            out.uid = *uid;
        } else if (format::startsWith(line, "VmRSS:")) {
            out.rss = kib(line.substr(6));
        } else if (format::startsWith(line, "VmSwap:")) {
            out.swap = kib(line.substr(7));
        }
        if (end == std::string_view::npos)
            break;
        pos = end + 1;
    }
    return out;
}

std::vector<std::string> readCmdline(int pid) {
    auto b = readFile("/proc/" + std::to_string(pid) + "/cmdline");
    std::vector<std::string> out;
    size_t pos = 0;
    while (pos <= b.size()) {
        auto z = b.find('\0', pos);
        auto part = std::string_view(b).substr(pos, z == std::string::npos ? std::string::npos : z - pos);
        if (!part.empty())
            out.push_back(format::lossy(part));
        if (z == std::string::npos)
            break;
        pos = z + 1;
    }
    return out;
}

std::optional<std::string> readCwd(int pid) {
    char buf[4096];
    auto path = "/proc/" + std::to_string(pid) + "/cwd";
    auto n = ::readlink(path.c_str(), buf, sizeof buf);
    if (n < 0)
        return std::nullopt;
    return std::string(buf, size_t(n));
}

std::string readCgroup(int pid) {
    auto s = readFile("/proc/" + std::to_string(pid) + "/cgroup");
    std::string_view sv = s;
    size_t pos = 0;
    while (pos < sv.size()) {
        auto end = sv.find('\n', pos);
        auto line = sv.substr(pos, end == std::string_view::npos ? std::string_view::npos : end - pos);
        if (format::startsWith(line, "0::"))
            return std::string(line.substr(3));
        if (end == std::string_view::npos)
            break;
        pos = end + 1;
    }
    return {};
}

std::vector<int> listPids() {
    std::vector<int> out;
    DIR *d = ::opendir("/proc");
    if (!d)
        return out;
    while (auto *e = ::readdir(d))
        if (auto pid = num<int>(e->d_name))
            out.push_back(*pid);
    ::closedir(d);
    return out;
}

double uptimeSecs() {
    auto text = readFile("/proc/uptime");
    auto w = format::splitWs(text);
    if (w.empty())
        return 0;
    try {
        return std::stod(std::string(w[0]));
    } catch (...) {
        return 0;
    }
}

double clockTicks() {
    long hz = ::sysconf(_SC_CLK_TCK);
    return hz > 0 ? double(hz) : 100.0;
}

std::uint32_t ownUid() { return ::getuid(); }

bool isSameProcess(int pid, std::uint64_t startTicks) {
    auto s = readStat(pid);
    return s && s->startTicks == startTicks && s->state != 'Z';
}

} // namespace hx::procfs
