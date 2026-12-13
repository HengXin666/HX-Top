#include "core/format.h"

#include <cmath>
#include <cstdio>
#include <fstream>
#include <sstream>

namespace hx::format {

static std::string printf1(const char *fmt, double v, const char *unit) {
    char buf[64];
    std::snprintf(buf, sizeof buf, fmt, v, unit);
    return buf;
}

std::string bytes(std::uint64_t b) {
    static constexpr const char *units[] = {"B", "KB", "MB", "GB", "TB"};
    double v = double(b);
    int i = 0;
    while (v >= 1024.0 && i + 1 < 5) {
        v /= 1024.0;
        ++i;
    }
    // fewer digits for large values keeps the text steady between refreshes
    if (i == 0)
        return std::to_string(b) + " B";
    return printf1(v < 10.0 ? "%.1f %s" : "%.0f %s", v, units[i]);
}

std::string duration(double secs) {
    std::uint64_t s = secs > 0 ? std::uint64_t(secs) : 0;
    if (s < 60)
        return std::to_string(s) + " 秒";
    if (s < 3600)
        return std::to_string(s / 60) + " 分钟";
    if (s < 86400)
        return std::to_string(s / 3600) + " 小时 " + std::to_string(s % 3600 / 60) + " 分";
    return std::to_string(s / 86400) + " 天 " + std::to_string(s % 86400 / 3600) + " 小时";
}

std::string cores(double pct) {
    double c = pct / 100.0;
    if (c >= 9.95)
        return printf1("%.0f %s", c, "核");
    if (c >= 0.095)
        return printf1("%.1f %s", c, "核");
    if (c >= 0.005)
        return printf1("%.2f %s", c, "核");
    return "0 核";
}

std::string hoursMin(double h) {
    long long m = std::llround(h * 60.0);
    if (m >= 60) {
        char buf[64];
        std::snprintf(buf, sizeof buf, "%lld 时 %02lld 分", m / 60, m % 60);
        return buf;
    }
    return std::to_string(m) + " 分";
}

std::string_view trim(std::string_view s) {
    const char *ws = " \t\n\r\f\v";
    auto b = s.find_first_not_of(ws);
    if (b == std::string_view::npos)
        return {};
    return s.substr(b, s.find_last_not_of(ws) - b + 1);
}

std::vector<std::string_view> splitWs(std::string_view s) {
    std::vector<std::string_view> out;
    size_t i = 0;
    while (i < s.size()) {
        while (i < s.size() && std::isspace((unsigned char)s[i]))
            ++i;
        size_t j = i;
        while (j < s.size() && !std::isspace((unsigned char)s[j]))
            ++j;
        if (j > i)
            out.push_back(s.substr(i, j - i));
        i = j;
    }
    return out;
}

std::string readFile(const std::string &path) {
    std::ifstream f(path, std::ios::binary);
    if (!f)
        return {};
    std::ostringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

bool startsWith(std::string_view s, std::string_view p) {
    return s.substr(0, p.size()) == p;
}
bool endsWith(std::string_view s, std::string_view p) {
    return s.size() >= p.size() && s.substr(s.size() - p.size()) == p;
}

std::string lossy(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    const auto *p = reinterpret_cast<const unsigned char *>(s.data());
    size_t n = s.size(), i = 0;
    while (i < n) {
        unsigned char c = p[i];
        int len = c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : (c >> 3) == 30 ? 4 : 0;
        bool ok = len > 0 && i + len <= n;
        for (int k = 1; ok && k < len; ++k)
            ok = (p[i + k] & 0xC0) == 0x80;
        if (ok && len > 1) {
            unsigned cp = c & (0xFF >> (len + 1));
            for (int k = 1; k < len; ++k)
                cp = (cp << 6) | (p[i + k] & 0x3F);
            static constexpr unsigned minCp[] = {0, 0, 0x80, 0x800, 0x10000};
            ok = cp >= minCp[len] && cp <= 0x10FFFF && !(cp >= 0xD800 && cp <= 0xDFFF);
        }
        if (ok) {
            out.append(s.substr(i, len));
            i += len;
        } else {
            out += "\xEF\xBF\xBD";
            // skip the lead byte and any continuation bytes that belonged to it
            ++i;
            while (i < n && (p[i] & 0xC0) == 0x80 && len > 1 && --len > 1)
                ++i;
        }
    }
    return out;
}

} // namespace hx::format
