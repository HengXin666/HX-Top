#include <algorithm>
#include <charconv>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <mutex>
#include <pwd.h>
#include <sstream>
#include <unistd.h>
#include <unordered_map>

#include "core/format.h"
#include "core/history/history.h"

namespace hx::history {

namespace {

// a small /proc file into buf (no allocation per process); empty on error
std::string_view slurp(const char *path, char *buf, std::size_t cap) {
    int fd = ::open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0)
        return {};
    std::size_t n = 0;
    while (n < cap) {
        auto r = ::read(fd, buf + n, cap - n);
        if (r <= 0)
            break;
        n += std::size_t(r);
    }
    ::close(fd);
    return {buf, n};
}

template <class T> T num(std::string_view s) {
    T v{};
    std::from_chars(s.data(), s.data() + s.size(), v);
    return v;
}

// fields of /proc/<pid>/stat after the comm, field 3 (state) at index 0
std::optional<ProcStat> parseStatLine(int pid, std::string_view s) {
    auto open = s.find('('), close = s.rfind(')');
    if (open == std::string_view::npos || close == std::string_view::npos || close < open)
        return std::nullopt;
    ProcStat p;
    p.pid = pid;
    p.comm = std::string(s.substr(open + 1, close - open - 1));
    std::string_view rest = s.substr(close + 1);
    std::string_view f[24];
    int n = 0;
    std::size_t i = 0;
    while (n < 24 && i < rest.size()) {
        while (i < rest.size() && rest[i] == ' ')
            ++i;
        auto j = rest.find(' ', i);
        if (j == std::string_view::npos)
            j = rest.size();
        if (j > i)
            f[n++] = rest.substr(i, j - i);
        i = j;
    }
    if (n < 22)
        return std::nullopt;
    p.ppid = num<int>(f[1]);
    p.ticks = num<std::uint64_t>(f[11]) + num<std::uint64_t>(f[12]);
    p.start = num<std::uint64_t>(f[19]);
    p.rssPages = num<std::uint64_t>(f[21]);
    return p;
}

std::string userOf(std::uint32_t uid) {
    static std::mutex mu;
    static std::unordered_map<std::uint32_t, std::string> cache;
    std::lock_guard lk(mu);
    if (auto it = cache.find(uid); it != cache.end())
        return it->second;
    passwd pw{}, *res = nullptr;
    char buf[1024];
    std::string name = getpwuid_r(uid, &pw, buf, sizeof buf, &res) == 0 && res ? res->pw_name : std::to_string(uid);
    cache.emplace(uid, name);
    return name;
}

// cut to at most n bytes without splitting a UTF-8 sequence
std::string cut(std::string s, std::size_t n) {
    if (s.size() <= n)
        return s;
    std::size_t k = n;
    while (k > 0 && (static_cast<unsigned char>(s[k]) & 0xC0) == 0x80)
        --k;
    s.resize(k);
    return s + "…";
}

} // namespace

Reading readNow(std::int64_t tMs) {
    Reading r;
    r.tMs = tMs;
    static thread_local std::vector<char> big(1 << 16);
    auto stat = slurp("/proc/stat", big.data(), big.size());
    std::size_t pos = 0;
    while (pos < stat.size()) {
        auto end = stat.find('\n', pos);
        auto line = stat.substr(pos, end == std::string_view::npos ? std::string_view::npos : end - pos);
        pos = end == std::string_view::npos ? stat.size() : end + 1;
        if (!format::startsWith(line, "cpu"))
            break;
        if (line.size() > 3 && line[3] != ' ') {
            ++r.threads;
            continue;
        }
        const std::string owned(line);
        auto f = format::splitWs(owned);
        // user nice system idle iowait irq softirq steal; guest time is already inside user
        for (std::size_t k = 1; k < f.size() && k <= 8; ++k)
            r.cpuTotal += num<std::uint64_t>(f[k]);
        if (f.size() > 5)
            r.cpuIdle = num<std::uint64_t>(f[4]) + num<std::uint64_t>(f[5]);
    }
    auto mem = slurp("/proc/meminfo", big.data(), big.size());
    for (auto [k, dst] : {std::pair{"MemTotal:", &r.memTotal}, std::pair{"MemAvailable:", &r.memAvail}})
        if (auto at = mem.find(k); at != std::string_view::npos) {
            auto v = format::trim(mem.substr(at + std::strlen(k), 24));
            *dst = num<std::uint64_t>(v.substr(0, v.find(' '))) * 1024;
        }

    if (DIR *d = ::opendir("/proc")) {
        char path[64], buf[1024];
        while (auto *e = ::readdir(d)) {
            if (e->d_name[0] < '1' || e->d_name[0] > '9')
                continue;
            int pid = num<int>(e->d_name);
            std::snprintf(path, sizeof path, "/proc/%d/stat", pid);
            if (auto p = parseStatLine(pid, slurp(path, buf, sizeof buf)))
                r.procs.push_back(std::move(*p));
        }
        ::closedir(d);
    }
    std::sort(r.procs.begin(), r.procs.end(), [](const ProcStat &a, const ProcStat &b) { return a.pid < b.pid; });
    return r;
}

std::string serialize(const Reading &r) {
    std::ostringstream o;
    o << "hx-top-record 1\n" << r.tMs << ' ' << r.cpuTotal << ' ' << r.cpuIdle << ' ' << r.threads << '\n';
    for (const auto &p : r.procs)
        o << p.pid << ' ' << p.start << ' ' << p.ticks << '\n';
    return o.str();
}

std::optional<Reading> deserialize(std::string_view text) {
    std::istringstream in{std::string(text)};
    std::string magic;
    int version = 0;
    if (!(in >> magic >> version) || magic != "hx-top-record" || version != 1)
        return std::nullopt;
    Reading r;
    if (!(in >> r.tMs >> r.cpuTotal >> r.cpuIdle >> r.threads))
        return std::nullopt;
    ProcStat p;
    while (in >> p.pid >> p.start >> p.ticks)
        r.procs.push_back(p);
    std::sort(r.procs.begin(), r.procs.end(), [](const ProcStat &a, const ProcStat &b) { return a.pid < b.pid; });
    return r;
}

Details procDetails(int pid) {
    Details d;
    char path[64], buf[4096];
    std::snprintf(path, sizeof path, "/proc/%d/status", pid);
    auto status = slurp(path, buf, sizeof buf);
    if (auto at = status.find("\nUid:"); at != std::string_view::npos)
        d.user = userOf(num<std::uint32_t>(format::trim(status.substr(at + 5, 16))));
    std::snprintf(path, sizeof path, "/proc/%d/exe", pid);
    char link[1024];
    if (auto n = ::readlink(path, link, sizeof link); n > 0)
        d.exe = format::lossy(std::string_view(link, std::size_t(n)));
    std::snprintf(path, sizeof path, "/proc/%d/cmdline", pid);
    auto raw = std::string(slurp(path, buf, sizeof buf));
    while (!raw.empty() && raw.back() == '\0')
        raw.pop_back();
    d.argv0 = format::lossy(std::string_view(raw).substr(0, raw.find('\0')));
    std::replace(raw.begin(), raw.end(), '\0', ' ');
    d.cmd = cut(format::lossy(raw), kCmdChars);
    return d;
}

double busyCores(const Reading &prev, const Reading &now) {
    if (now.cpuTotal <= prev.cpuTotal)
        return 0;
    const double total = double(now.cpuTotal - prev.cpuTotal);
    const double idle = now.cpuIdle >= prev.cpuIdle ? double(now.cpuIdle - prev.cpuIdle) : 0;
    return std::clamp((total - idle) / total, 0.0, 1.0) * now.threads;
}

Snapshot diff(const Reading &prev, const Reading &now, Why why, std::string_view by, double hz, std::uint64_t pageSize,
              const DetailsFn &details) {
    Snapshot s;
    s.t = now.tMs / 1000;
    s.secs = double(now.tMs - prev.tMs) / 1000.0;
    s.why = why;
    s.by = std::string(by);
    s.cpu = busyCores(prev, now);
    s.threads = now.threads;
    s.memTotal = now.memTotal;
    s.memUsed = now.memTotal > now.memAvail ? now.memTotal - now.memAvail : 0;
    if (s.secs <= 0 || hz <= 0)
        return s;

    struct Row {
        const ProcStat *p;
        double cpu;
    };
    std::vector<Row> rows;
    rows.reserve(now.procs.size());
    for (const auto &p : now.procs) {
        auto it = std::lower_bound(prev.procs.begin(), prev.procs.end(), p.pid,
                                   [](const ProcStat &a, int pid) { return a.pid < pid; });
        const bool same = it != prev.procs.end() && it->pid == p.pid && it->start == p.start;
        // a process new since prev started inside the interval: all of its ticks belong to it
        const std::uint64_t d = same ? (p.ticks >= it->ticks ? p.ticks - it->ticks : 0) : p.ticks;
        rows.push_back({&p, double(d) / hz / s.secs});
    }
    std::vector<const ProcStat *> picked;
    // ties (an idle machine) go to the larger process rather than to whichever kernel thread sorts first
    std::sort(rows.begin(), rows.end(), [](const Row &a, const Row &b) {
        return a.cpu != b.cpu ? a.cpu > b.cpu : a.p->rssPages > b.p->rssPages;
    });
    for (std::size_t i = 0; i < rows.size() && picked.size() < std::size_t(kTopByCpu); ++i)
        picked.push_back(rows[i].p);
    std::vector<const ProcStat *> byRss;
    for (const auto &p : now.procs)
        byRss.push_back(&p);
    std::sort(byRss.begin(), byRss.end(), [](auto *a, auto *b) { return a->rssPages > b->rssPages; });
    int extra = 0;
    for (auto *p : byRss) {
        if (extra >= kTopByRss)
            break;
        if (std::find(picked.begin(), picked.end(), p) == picked.end()) {
            picked.push_back(p);
            ++extra;
        }
    }
    auto cpuOf = [&](const ProcStat *p) {
        for (const auto &r : rows)
            if (r.p == p)
                return r.cpu;
        return 0.0;
    };
    auto commOf = [&](int pid) {
        auto it = std::lower_bound(now.procs.begin(), now.procs.end(), pid,
                                   [](const ProcStat &a, int x) { return a.pid < x; });
        return it != now.procs.end() && it->pid == pid ? it->comm : std::string();
    };
    for (auto *p : picked) {
        auto d = details ? details(p->pid) : Details{};
        // like ProcInfo::exeName: argv[0]'s basename, else comm (Electron rewrites argv[0] into a title)
        std::string name = d.argv0.substr(d.argv0.rfind('/') + 1);
        if (name.empty() || name.find(' ') != std::string::npos)
            name = p->comm;
        s.top.push_back({p->pid, p->ppid, std::move(name), std::move(d.exe), std::move(d.cmd), std::move(d.user),
                         commOf(p->ppid), cpuOf(p), p->rssPages * pageSize});
    }
    return s;
}

} // namespace hx::history
