#include "core/paths.h"

namespace hx::paths {

std::vector<std::string_view> components(std::string_view path) {
    std::vector<std::string_view> parts;
    if (!path.empty() && path[0] == '/')
        parts.push_back("/");
    size_t pos = 0;
    while (pos <= path.size()) {
        auto sl = path.find('/', pos);
        auto c = path.substr(pos, sl == std::string_view::npos ? std::string_view::npos : sl - pos);
        if (!c.empty() && c != ".")
            parts.push_back(c);
        if (sl == std::string_view::npos)
            break;
        pos = sl + 1;
    }
    return parts;
}

std::string joinComponents(std::span<const std::string_view> parts) {
    std::string out;
    for (auto c : parts) {
        if (c == "/") {
            out = "/";
            continue;
        }
        if (!out.empty() && out.back() != '/')
            out += '/';
        out += c;
    }
    return out;
}

std::string fileName(const std::string &path) {
    auto parts = components(path);
    if (parts.empty() || parts.back() == "/" || parts.back() == "..")
        return {};
    return std::string(parts.back());
}

std::string parentDir(const std::string &path) {
    auto parts = components(path);
    if (parts.size() <= 1)
        return parts.empty() ? std::string() : std::string(parts[0] == "/" ? "" : "");
    return joinComponents(std::span(parts).first(parts.size() - 1));
}

std::string join(const std::string &a, std::string_view b) {
    if (!b.empty() && b.front() == '/')
        return std::string(b);
    if (a.empty())
        return std::string(b);
    return a.back() == '/' ? a + std::string(b) : a + "/" + std::string(b);
}

bool startsWith(const std::string &path, const std::string &base) {
    auto p = components(path), b = components(base);
    if (b.size() > p.size())
        return false;
    for (size_t i = 0; i < b.size(); ++i)
        if (p[i] != b[i])
            return false;
    return true;
}

} // namespace hx::paths
