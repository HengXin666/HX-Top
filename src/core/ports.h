// Listening TCP ports per process: /proc/net/tcp{,6} inodes matched against /proc/pid/fd
#pragma once

#include <cstdint>
#include <map>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace hx::ports {

std::vector<std::pair<std::uint64_t, std::uint16_t>> parseTcpTable(std::string_view s);
// socket inode -> port
std::unordered_map<std::uint64_t, std::uint16_t> listeningInodes();
// Scans the fds of the given processes; unreadable ones (other users) are skipped
std::map<int, std::vector<std::uint16_t>> byPid(const std::vector<int> &pids);

} // namespace hx::ports
