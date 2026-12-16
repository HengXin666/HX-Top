// Chains traced hop by hop from live data. A connection's next hop is the process on the other end of a
// local socket, the process holding the TUN the connection is routed into, or the interface it leaves
// through; nothing is matched by process name. Pure: Snapshot in, chains out.
#pragma once

#include "types.h"

namespace hx::netchain {

// Where one socket's traffic goes next.
struct Step {
    enum Kind { Peer, Tun, Egress, Broken };
    Kind kind = Broken;
    QString to;    // next node: "pid:N", "uid:N" (owner not readable)
    QString iface; // Tun: the device; Egress: the interface it leaves through
    QString tail;  // Egress: internet | lan
    QString via;   // what the hop went through: "127.0.0.1:7890", "wlo1"
    bool inferred = false;
    QString evidence;
    QString reason; // Broken: unknown_peer | no_route | tun_owner_unknown
    QString detail; // Broken: words for the reason
};

// The out-edges of one node, sockets with the same next hop folded together.
struct Link {
    QString from;
    Step step;
    QList<int> sockets; // indices into Snapshot::sockets
    int apiConns = 0;   // flows only a controller API reports (sources outside this machine's sockets)
    double rateBps = 0;
    quint64 bytes = 0;
};

struct NodeInfo {
    QString id;
    QString label;
    QString detail;
    int pid = 0;
    quint32 uid = 0;
};

struct Trace {
    QList<Chain> chains;            // head first; every chain ends at a tail, a break or a loop
    QHash<QString, NodeInfo> nodes; // by id
    QHash<QString, QList<Link>> out;
    QHash<QString, int> inbound; // node -> connections other nodes send into it
    QList<int> outbound;         // sockets that open a connection (accepted and listening ones excluded)
    QHash<int, QString> target;  // outbound socket -> where it is really going (API host or remote)
    QHash<int, QString> headOf;  // outbound socket -> node id that opened it
    QHash<int, QString> nextOf;  // outbound socket -> label of its next hop
    QHash<int, QString> ruleOf;  // outbound socket -> the next hop's API rule for it
    int omitted = 0;             // chains past the per-head limit, counted, not shown
};

struct TraceLimits {
    int depth = 16; // hops before a chain is reported broken as too deep
    int chainsPerHead = 48;
};

Trace traceChains(const Snapshot &s, const TraceLimits &lim = {});

// One socket's next hop. Exposed for tests.
Step resolveSocket(const Snapshot &s, int socketIndex);

// "pid:N" for a readable owner, "uid:N" otherwise.
QString nodeOf(const Socket &so);

} // namespace hx::netchain
