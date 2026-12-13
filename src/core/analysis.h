// One snapshot with origins, groups and listening ports: what every process list is built from
#pragma once

#include <map>
#include <optional>
#include <string_view>
#include <vector>

#include "core/kill.h"
#include "core/origin.h"

namespace hx {

struct Analysis {
    Snapshot snap;
    std::map<int, origin::Attribution> attrs;
    std::vector<origin::Group> groups;
    std::map<int, std::vector<std::uint16_t>> ports;

    // Ports are only scanned for the user's own processes; other users' fds are unreadable anyway
    static Analysis build(Snapshot snap, origin::RepoCache &repos);
    static Analysis withPorts(Snapshot snap, origin::RepoCache &repos, std::map<int, std::vector<std::uint16_t>> ports);

    std::vector<std::uint16_t> groupPorts(const origin::Group &g) const;
    // Why a group member is left alone by "end group", or empty when it may be ended
    std::string_view protectedReason(int pid) const;
    std::vector<kill::Target> groupTargets(const origin::Group &g) const;
};

} // namespace hx
