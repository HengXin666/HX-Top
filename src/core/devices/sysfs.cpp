#include "core/devices/sysfs.h"

#include <algorithm>
#include <climits>
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>

#include "core/format.h"

namespace hx::devices::sysfs {

std::string text(const std::string &path) { return std::string(format::trim(format::readFile(path))); }

std::optional<double> number(const std::string &path) {
    auto t = text(path);
    if (t.empty())
        return std::nullopt;
    try {
        std::size_t used = 0;
        double v = std::stod(t, &used);
        return used == t.size() ? std::optional(v) : std::nullopt;
    } catch (...) {
        return std::nullopt;
    }
}

std::optional<std::uint64_t> integer(const std::string &path) {
    auto t = text(path);
    if (t.empty() || t[0] == '-')
        return std::nullopt;
    try {
        std::size_t used = 0;
        auto v = std::stoull(t, &used);
        return used == t.size() ? std::optional(v) : std::nullopt;
    } catch (...) {
        return std::nullopt;
    }
}

std::vector<std::string> list(const std::string &dir) {
    std::vector<std::string> out;
    if (DIR *d = ::opendir(dir.c_str())) {
        while (auto *e = ::readdir(d))
            if (e->d_name[0] != '.')
                out.emplace_back(e->d_name);
        ::closedir(d);
    }
    std::sort(out.begin(), out.end());
    return out;
}

std::string linkName(const std::string &path) {
    char buf[PATH_MAX];
    auto n = ::readlink(path.c_str(), buf, sizeof buf - 1);
    if (n <= 0)
        return {};
    std::string s(buf, std::size_t(n));
    auto slash = s.rfind('/');
    return slash == std::string::npos ? s : s.substr(slash + 1);
}

bool exists(const std::string &path) {
    struct stat st;
    return ::stat(path.c_str(), &st) == 0;
}

} // namespace hx::devices::sysfs
