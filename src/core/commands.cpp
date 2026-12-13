// The CLI command table: one line per command, in the order the usage text lists them
#include "core/cli.h"
#include "core/json.h"
#include "core/machine.h"
#include "hx_version.h"

namespace hx::cli {
namespace {

int runVersion(Args, bool) {
    auto m = machine::read();
    json::Writer w;
    w.beginObject()
        .field("schema", "hx-top/1")
        .field("version", kVersion)
        .field("host", m.host)
        .field("os", m.os)
        .field("cpu", m.cpu)
        .endObject();
    return print(w.str());
}

constexpr Command kCommands[] = {
    {"version", "  version                        HX-Top version and what machine it runs on", runVersion},
};

} // namespace

std::span<const Command> commands() {
    return kCommands;
}

} // namespace hx::cli
