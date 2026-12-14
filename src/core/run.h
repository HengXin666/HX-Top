// Runs a program with an argument vector (no shell) and collects its output; used only on explicit requests
#pragma once

#include <map>
#include <optional>
#include <string>
#include <vector>

namespace hx::run {

struct Result {
    int status = -1; // exit code, -1 when it could not start or was killed
    std::string out;
    std::string err;
    bool ok() const { return status == 0; }
};

// env entries replace or add variables for the child only
Result capture(const std::vector<std::string> &argv, const std::map<std::string, std::string> &env = {});

} // namespace hx::run
