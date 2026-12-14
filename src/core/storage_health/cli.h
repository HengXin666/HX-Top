// `hx-top [--json] storage health|map`: drive health and the space map without a display
#pragma once

#include "core/cli.h"

namespace hx::storage_health {
int runStorageCommand(hx::cli::Args args, bool json);
}
