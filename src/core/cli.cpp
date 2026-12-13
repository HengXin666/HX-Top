#include "core/cli.h"

#include <algorithm>
#include <charconv>
#include <cstdio>

namespace hx::cli {

std::string usage() {
    std::string out = "usage: hx-top --json <command>";
    for (const auto &c : commands()) {
        out += '\n';
        out += c.usage;
    }
    return out;
}

std::optional<int> tryRun(int argc, char **argv) {
    std::vector<std::string> rest;
    bool json = false;
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "--json")
            json = true;
        else
            rest.push_back(std::move(a));
    }
    auto all = commands();
    auto cmd = rest.empty() ? all.end()
                            : std::find_if(all.begin(), all.end(), [&](const Command &c) { return c.name == rest[0]; });
    if (cmd == all.end()) {
        if (json) {
            std::fprintf(stderr, "%s\n", usage().c_str());
            return 2;
        }
        return std::nullopt;
    }
    try {
        return cmd->run(Args(rest).subspan(1), json);
    } catch (const UsageError &e) {
        std::fprintf(stderr, "hx-top: %s\n%s\n", e.what(), usage().c_str());
        return 2;
    }
}

int print(const std::string &json) {
    std::fwrite(json.data(), 1, json.size(), stdout);
    std::fputc('\n', stdout);
    std::fflush(stdout);
    return 0;
}

long long opt(Args args, std::string_view name, long long fallback) {
    auto it = std::find(args.begin(), args.end(), name);
    if (it == args.end())
        return fallback;
    long long v = 0;
    if (++it != args.end()) {
        auto [p, ec] = std::from_chars(it->data(), it->data() + it->size(), v);
        if (ec == std::errc() && p == it->data() + it->size() && v >= 0)
            return v;
    }
    throw UsageError(std::string(name) + " needs a number");
}

bool has(Args args, std::string_view flag) {
    return std::find(args.begin(), args.end(), flag) != args.end();
}

} // namespace hx::cli
