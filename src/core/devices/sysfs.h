// Small readers for sysfs and procfs values
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace hx::devices::sysfs {

std::string text(const std::string &path); // trimmed, empty when unreadable
std::optional<double> number(const std::string &path);
std::optional<std::uint64_t> integer(const std::string &path);
std::vector<std::string> list(const std::string &dir); // entry names, sorted
std::string linkName(const std::string &path);          // basename of a symlink target
bool exists(const std::string &path);

} // namespace hx::devices::sysfs
