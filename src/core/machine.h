// What the machine is: host name, system and processor model, read from procfs
#pragma once

#include <optional>
#include <string>
#include <string_view>

namespace hx::machine {

struct Machine {
    std::string host;
    std::string os;
    std::string cpu;
};

// PRETTY_NAME from an os-release file
std::optional<std::string> osName(std::string_view osRelease);
// The first "model name" of /proc/cpuinfo without the vendor's filler words
std::optional<std::string> cpuModel(std::string_view cpuinfo);
Machine read();
std::optional<double> uptimeSecs();

} // namespace hx::machine
