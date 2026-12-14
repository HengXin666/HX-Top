// Memory by origin group, labelled the way a person would name it
#pragma once

#include <string>
#include <utility>
#include <vector>

#include "core/analysis.h"

namespace hx::shares {

inline constexpr std::size_t kTopGroups = 5;
// short human name: the project and worktree when known, else the source or main program
std::string groupLabel(const Analysis &a, const origin::Group &g);
// top groups by memory plus swap, equal labels merged as "name x2", then everything else as "其他"
std::vector<std::pair<std::string, std::uint64_t>> groupShares(const Analysis &a);

} // namespace hx::shares
