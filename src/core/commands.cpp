// The CLI command table: one line per command, in the order the usage text lists them
#include "core/cli.h"
#include "core/json.h"
#include "core/machine.h"
#include "core/netchain/cli.h"
#include "hx_version.h"

namespace hx::cli {

int runSnapshot(Args, bool);
int runProblems(Args, bool);
int runExplain(Args, bool);
int runKillGroup(Args, bool);
int runStorage(Args, bool);
int runUpdate(Args, bool);
int runHistoryCli(Args, bool);
int runSnapshotsCli(Args, bool);
int runRecordCli(Args, bool);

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
    {"snapshot", "  snapshot [--sample-ms N]       every process with its source, workspace, ports and rule",
     runSnapshot},
    {"problems", "  problems [--sample-ms N]       idle-but-heavy, duplicates, sustained CPU, repeated crashes",
     runProblems},
    {"explain", "  explain <pid>                  what a process is, who started it, whether it is safe to close",
     runExplain},
    {"kill-group",
     "  kill-group <id> [--grace-secs N] [--dry-run]\n"
     "                                 SIGTERM a group's endable members, SIGKILL them after the grace period",
     runKillGroup},
    {"storage",
     "  storage df                     real filesystems with size, used and free\n"
     "  storage scan <path> [--depth N] [--top N]\n"
     "                                 sizes on disk under path, one filesystem, largest first\n"
     "  storage suggest [<path>]       what could be cleaned, with risk and whether it comes back by itself\n"
     "  storage clean <id...> [--yes] [--permanent]\n"
     "                                 remove suggestions by id; without --yes only lists them;\n"
     "                                 moves to the trash unless --permanent (safe caches only)\n"
     "  storage health [--no-refresh]  drive health from SMART (UDisks2, no root)\n"
     "  storage map [PATH] [--top N]   biggest entries under PATH (default /home), one filesystem",
     runStorage},
    {"update", "  update [--check]               check GitHub for a newer AppImage (--check) or install it in place",
     runUpdate},
    {"version", "  version                        HX-Top version and what machine it runs on", runVersion},
    {"net",
     "  net chains [--pid N] [--interval-ms N]\n"
     "                                 per-process proxy chains, proxy-over-proxy, storms, retrans\n"
     "  net topology [--interval-ms N] interfaces, proxies, programs, gateway as a graph: link state and rates",
     netchain::runNetCli},
    {"network", "  network topology               same as net topology", netchain::runNetCli},
    {"history",
     "  history [--since 24h] [--until TIME]\n"
     "                                 CPU (busy cores) and memory per minute, avg and peak",
     runHistoryCli},
    {"snapshots",
     "  snapshots [--since 1h] [--until TIME] [--limit N] [--pid N] [--spikes] | --at TIME\n"
     "                                 the top processes recorded at each moment; TIME is 14:05, -30m,\n"
     "                                 2026-12-20 14:05 or unix seconds",
     runSnapshotsCli},
    {"record",
     "  record [--enable [--every SECS] | --disable | --status]\n"
     "                                 record once (what the user timer runs), or turn on/off the\n"
     "                                 systemd user timer that records while HX-Top is closed",
     runRecordCli},
};

} // namespace

std::span<const Command> commands() {
    return kCommands;
}

} // namespace hx::cli
