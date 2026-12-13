// Lexical path helpers that behave like Rust's Path (components, file_name, parent, ancestors)
#pragma once

#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace hx::paths {

// "/" first for an absolute path, then the non-empty parts; "." parts are dropped
std::vector<std::string_view> components(std::string_view path);
std::string joinComponents(std::span<const std::string_view> parts);
// Last component, empty for "/" or a path ending in ".."
std::string fileName(const std::string &path);
// Everything but the last component; empty when there is none
std::string parentDir(const std::string &path);
// a/b joined like PathBuf::join (an absolute b replaces a)
std::string join(const std::string &a, std::string_view b);
// Path::starts_with: whole components only
bool startsWith(const std::string &path, const std::string &base);

} // namespace hx::paths
