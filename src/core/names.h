// Short device names for tight places such as the sidebar
#pragma once

#include <string>

namespace hx::names {

// "13th Gen Intel(R) Core(TM) i9-14900HX" -> "i9-14900HX"
std::string cpu(const std::string &model);
// "NVIDIA GeForce RTX 4080 Laptop GPU" -> "RTX 4080 Laptop", "Raptor Lake-S UHD Graphics" -> "UHD Graphics"
std::string gpu(const std::string &name);
// "Predator SSD GM7 M.2 2TB" -> "Predator SSD GM7"; a trailing capacity is dropped
std::string disk(const std::string &model);

} // namespace hx::names
