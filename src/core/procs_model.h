// What the Processes page lists: groups by origin, by app name, or every process flat; a search keeps matches only
#pragma once

#include <string>
#include <vector>

#include "core/analysis.h"

namespace hx::procs {

enum class Mode { Origin, App, Flat };

struct GroupModel {
    std::string key, name;
    // names to look up the app icon by
    std::vector<std::string> hints;
    std::string sub;
    // members, largest first
    std::vector<int> pids;
    std::uint64_t mem = 0;
    double cpu = 0;
};

double cpuOf(const Analysis &a, int pid);
// name, command line, pid or a listening port contains the query (already lower case)
bool matches(const Analysis &a, int pid, const std::string &q);
std::string portsText(const std::vector<std::uint16_t> &ports);
std::vector<GroupModel> build(const Analysis &a, Mode mode, const std::string &q);
// "3:57" under a day, else "2 天"
std::string hm(double secs);

} // namespace hx::procs
