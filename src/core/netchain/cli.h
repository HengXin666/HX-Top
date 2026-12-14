// `hx-top --json net chains [--pid N] [--interval-ms N]`
#pragma once

#include "core/cli.h"

namespace hx::netchain {

// args are the words after "net". Prints one JSON document, returns the exit code.
int runNetCli(hx::cli::Args args, bool json);

} // namespace hx::netchain
