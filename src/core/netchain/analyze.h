// Snapshot -> per-process chains, per-host rows and plain-Chinese warnings.
// Pure: no I/O, so recorded fixtures test it exactly.
#pragma once

#include "types.h"

namespace hx::netchain {

struct Thresholds {
    int stormConns = 200;   // one program holding this many connections
    int stormPerHost = 100; // or this many to one host
    quint32 retransPerGroup = 200;
    double retransSocketShare = 0.25; // share of sockets that retransmitted
    int retransMinSockets = 20;
    double resetsPerSec = 5;
    double burnCpuPct = 50; // one core = 100
    double burnMaxBps = 64 * 1024;
    int closeWait = 50;
};

Report analyze(const Snapshot &s, const Thresholds &t = {});

// Part of analyze(): traffic warnings (warnings.cpp). `owner` is the TUN-owning core or null.
void addTrafficWarnings(Report &rep, const Snapshot &s, const Thresholds &t, const MihomoInstance *owner);

// Only the groups/hosts touching `pid` (warnings that name it are kept too).
Report filterPid(const Report &r, int pid);

} // namespace hx::netchain
