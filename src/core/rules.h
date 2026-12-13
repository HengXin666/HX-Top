// Plain-language rule table: known commands, what they are, and whether closing them is safe
#pragma once

#include <initializer_list>
#include <span>
#include <string_view>

#include "core/procfs.h"

namespace hx::rules {

enum class Safety {
    Safe,    // closing it loses nothing the user cannot restart
    Caution, // check whether you still need it first
    Keep,    // part of the desktop or an app in use; leave it
};
std::string_view label(Safety s);
// snake_case name used in JSON
std::string_view key(Safety s);

struct Rule {
    std::string_view id;
    // argv[0] basename or comm; a trailing * matches a prefix; empty matches any
    std::span<const std::string_view> names;
    // the command line must contain one of these; empty needs none
    std::span<const std::string_view> args;
    std::string_view title;
    std::string_view what;
    Safety safety;
    std::string_view advice;
};

std::span<const Rule> all();
const Rule *match(const procfs::ProcInfo &p);

} // namespace hx::rules
