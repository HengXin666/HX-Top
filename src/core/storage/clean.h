// Removing what the user picked: safety checks, XDG trash, explicit permanent delete, a log of every removal
#pragma once

#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "core/storage/suggest.h"

namespace hx::storage {

enum class Mode { Trash, Permanent };
std::string_view modeKey(Mode m);

// where removal may happen and where its traces go
struct Env {
    std::string home;
    std::uint32_t uid = 0;
    std::string trash; // $XDG_DATA_HOME/Trash
    std::string log;   // append-only record of removals
    static std::optional<Env> fromSystem();
};

struct Removed {
    std::string path;
    std::uint64_t bytes;
    Mode mode;
    std::optional<std::string> trashedAs;
};

struct Report {
    std::vector<Removed> removed;
    // refused by a safety rule, untouched
    std::vector<std::pair<std::string, std::string>> refused;
    // tried and failed, possibly partly removed
    std::vector<std::pair<std::string, std::string>> failed;
    std::uint64_t freed() const;
    void write(json::Writer &w) const;
};

// why this path must not be removed this way, or empty when it may
std::string refusal(const std::string &path, Mode mode, const Suggestion &s, const Env &env);
std::string localTime();
// removes the picked suggestions one by one; every check runs again right before each removal
Report clean(const std::vector<Suggestion> &items, Mode mode, const Env &env);

} // namespace hx::storage
