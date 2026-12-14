// Short human strings for sizes, durations and CPU time
#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace hx::format {

std::string bytes(std::uint64_t b);
std::string duration(double secs);
// pct is percent of one core: 120 -> "1.2 核"
std::string cores(double pct);
// Battery time left: "2 时 05 分", "38 分"
std::string hoursMin(double h);

// Small text helpers shared by the parsers
std::string_view trim(std::string_view s);
std::vector<std::string_view> splitWs(std::string_view s);
// views into a temporary would dangle
std::vector<std::string_view> splitWs(std::string &&) = delete;
std::string readFile(const std::string &path);
bool startsWith(std::string_view s, std::string_view p);
bool endsWith(std::string_view s, std::string_view p);
// Invalid UTF-8 bytes become U+FFFD, like Rust's from_utf8_lossy
std::string lossy(std::string_view s);

} // namespace hx::format
