#include "core/ports.h"

#include <algorithm>
#include <charconv>
#include <dirent.h>
#include <string>
#include <unistd.h>

#include "core/format.h"

namespace hx::ports {

std::vector<std::pair<std::uint64_t, std::uint16_t>> parseTcpTable(std::string_view s) {
    std::vector<std::pair<std::uint64_t, std::uint16_t>> out;
    size_t pos = s.find('\n');
    while (pos != std::string_view::npos && pos < s.size()) {
        auto end = s.find('\n', pos + 1);
        auto line = s.substr(pos + 1, end == std::string_view::npos ? std::string_view::npos : end - pos - 1);
        pos = end;
        auto f = format::splitWs(line);
        if (f.size() < 10 || f[3] != "0A")
            continue;
        auto local = f[1].substr(f[1].rfind(':') + 1);
        unsigned port = 0;
        std::uint64_t inode = 0;
        auto [p1, e1] = std::from_chars(local.data(), local.data() + local.size(), port, 16);
        auto [p2, e2] = std::from_chars(f[9].data(), f[9].data() + f[9].size(), inode);
        if (e1 != std::errc() || e2 != std::errc() || port > 0xffff || p1 != local.data() + local.size() ||
            p2 != f[9].data() + f[9].size())
            continue;
        out.emplace_back(inode, std::uint16_t(port));
    }
    return out;
}

std::unordered_map<std::uint64_t, std::uint16_t> listeningInodes() {
    std::unordered_map<std::uint64_t, std::uint16_t> out;
    for (const char *t : {"/proc/net/tcp", "/proc/net/tcp6"})
        for (auto [inode, port] : parseTcpTable(format::readFile(t)))
            out[inode] = port;
    return out;
}

std::map<int, std::vector<std::uint16_t>> byPid(const std::vector<int> &pids) {
    std::map<int, std::vector<std::uint16_t>> out;
    auto inodes = listeningInodes();
    if (inodes.empty())
        return out;
    char link[128];
    for (int pid : pids) {
        auto dir = "/proc/" + std::to_string(pid) + "/fd";
        DIR *d = ::opendir(dir.c_str());
        if (!d)
            continue;
        std::vector<std::uint16_t> ports;
        while (auto *e = ::readdir(d)) {
            if (e->d_name[0] == '.')
                continue;
            auto n = ::readlinkat(::dirfd(d), e->d_name, link, sizeof link - 1);
            if (n <= 9)
                continue;
            std::string_view l(link, size_t(n));
            if (!format::startsWith(l, "socket:[") || l.back() != ']')
                continue;
            auto num = l.substr(8, l.size() - 9);
            std::uint64_t inode = 0;
            auto [p, ec] = std::from_chars(num.data(), num.data() + num.size(), inode);
            if (ec != std::errc())
                continue;
            if (auto it = inodes.find(inode); it != inodes.end())
                ports.push_back(it->second);
        }
        ::closedir(d);
        if (!ports.empty()) {
            std::sort(ports.begin(), ports.end());
            ports.erase(std::unique(ports.begin(), ports.end()), ports.end());
            out.emplace(pid, std::move(ports));
        }
    }
    return out;
}

} // namespace hx::ports
