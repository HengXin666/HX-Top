// Headless entry: `hx-top [--json] <command> ...` runs before any Qt GUI object exists
#pragma once

#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace hx::cli {

using Args = std::span<const std::string>;

struct Command {
    std::string_view name;
    // Lines appended to the usage text, already indented like the others
    std::string_view usage;
    // args are the words after the command name, without --json
    int (*run)(Args args, bool json);
};

// Thrown by a command for a bad invocation: printed as "hx-top: <msg>" plus the usage, exit code 2
struct UsageError : std::runtime_error {
    using std::runtime_error::runtime_error;
};

// The registered commands, in usage order (commands.cpp)
std::span<const Command> commands();

std::string usage();

// Some(exit code) when argv asked for the CLI, nullopt to start the GUI
std::optional<int> tryRun(int argc, char **argv);

// Writes one JSON document and a newline to stdout; returns 0
int print(const std::string &json);

// Value of `--name N`, or fallback; throws UsageError("--name needs a number") on a bad value
long long opt(Args args, std::string_view name, long long fallback);
bool has(Args args, std::string_view flag);

} // namespace hx::cli
