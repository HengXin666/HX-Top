#include "core/machine.h"

#include <filesystem>

#include "core/format.h"

namespace hx::machine {

using format::readFile;
using format::trim;

std::optional<std::string> osName(std::string_view text) {
    size_t pos = 0;
    while (pos <= text.size()) {
        auto end = text.find('\n', pos);
        auto line = text.substr(pos, end == std::string_view::npos ? std::string_view::npos : end - pos);
        if (format::startsWith(line, "PRETTY_NAME=")) {
            auto v = trim(line.substr(12));
            while (!v.empty() && v.front() == '"')
                v.remove_prefix(1);
            while (!v.empty() && v.back() == '"')
                v.remove_suffix(1);
            if (v.empty())
                return std::nullopt;
            return std::string(v);
        }
        if (end == std::string_view::npos)
            break;
        pos = end + 1;
    }
    return std::nullopt;
}

std::optional<std::string> cpuModel(std::string_view cpuinfo) {
    auto at = cpuinfo.find("model name");
    if (at == std::string_view::npos)
        return std::nullopt;
    auto line = cpuinfo.substr(at + 10);
    line = line.substr(0, line.find('\n'));
    auto colon = line.find(':');
    if (colon == std::string_view::npos)
        return std::nullopt;
    std::string out;
    for (auto w : format::splitWs(trim(line.substr(colon + 1)))) {
        if (w == "(R)" || w == "(TM)" || w == "CPU" || w == "Processor" || format::endsWith(w, "-Core"))
            continue;
        for (std::string_view suf : {"(R)", "(TM)"})
            while (format::endsWith(w, suf))
                w.remove_suffix(suf.size());
        if (w.empty() || w == "@")
            continue;
        if (format::endsWith(w, "GHz"))
            break;
        if (!out.empty())
            out += ' ';
        out += w;
    }
    if (out.empty())
        return std::nullopt;
    return out;
}

Machine read() {
    auto osRelease = std::filesystem::exists("/etc/os-release") ? readFile("/etc/os-release")
                                                                 : readFile("/usr/lib/os-release");
    return Machine{
        std::string(trim(readFile("/proc/sys/kernel/hostname"))),
        osName(osRelease).value_or(""),
        cpuModel(readFile("/proc/cpuinfo")).value_or(""),
    };
}

std::optional<double> uptimeSecs() {
    auto text = readFile("/proc/uptime");
    auto words = format::splitWs(text);
    if (words.empty())
        return std::nullopt;
    try {
        return std::stod(std::string(words[0]));
    } catch (...) {
        return std::nullopt;
    }
}

} // namespace hx::machine
