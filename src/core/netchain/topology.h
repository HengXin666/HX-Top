// The 拓扑 view: a graph seen from the network interfaces. Programs -> local proxies -> TUN -> the core
// that owns it -> interfaces -> gateway -> internet, with link state and live rates on every wire.
// Pure: one refresh's Snapshot, its Report, the interfaces and the default routes in; nodes, edges and a
// layered left-to-right layout (column and row, the view turns them into pixels) out.
#pragma once

#include "types.h"

#include <string>

namespace hx::netchain {

// Interfaces share one column: physical, bridges, loopback, VPN and other virtual links (TUN sits before
// the core that owns it).
inline bool isNetKind(const QString &k) {
    return k == QLatin1String("nic") || k == QLatin1String("bridge") || k == QLatin1String("loopback") ||
           k == QLatin1String("vpn") || k == QLatin1String("virtual");
}

struct TopoNode {
    QString id;
    QString kind; // internet | gateway | nic | tun | bridge | loopback | vpn | virtual | proxy | process | others
    QString label;
    QString sub;          // one line under the label: address, pid, mode
    QStringList detail;   // hover lines
    QList<quint16> ports; // a proxy's listening ports
    bool up = true;       // interfaces: link up; gateway / internet: reachable through an interface that is up
    bool warn = false;    // part of a proxy-over-proxy or a loop
    double rxBps = -1;    // interfaces
    double txBps = -1;
    double rateBps = -1; // programs and proxies: socket or API bytes over the interval
    int conns = 0;
    int layer = 0; // column, left to right
    int order = 0; // row inside the column
};

struct TopoEdge {
    QString from;
    QString to;
    QString kind; // proxy | local | capture | direct | tun | egress | forward | uplink | internet
    bool up = true;
    double bps = -1; // -1 unknown
    int conns = 0;
    bool loop = false; // proxy-over-proxy or a core receiving its own traffic back
    QString state;     // words when the wire is down: 无载波, 未启用
};

struct TopoWarning {
    QString kind;
    QString severity;
    QString title;
};

struct Topology {
    qint64 tsMs = 0;
    double intervalS = 0;
    QList<TopoNode> nodes;
    QList<TopoEdge> edges;
    QList<TopoWarning> warnings; // proxy_over_proxy and loop, from the report
    int programsShown = 0;
    int programsTotal = 0;
    int totalSockets = 0;
    QString uplink; // interface carrying the main default route
};

struct TopoLimits {
    int programs = 12; // programs beyond this fold into one node
    int ports = 6;     // listening ports listed per proxy
};

Topology buildTopology(const Snapshot &s, const Report &r, const QList<Nic> &nics, const QList<DefaultRoute> &routes,
                       const TopoLimits &lim = {});

// Columns by longest path from the programs (loop wires ignored), interfaces / gateway / internet pinned to
// the last three columns, rows by barycenter sweeps. Part of buildTopology; exposed for tests.
void layoutTopology(Topology &t);

std::string topologyJson(const Topology &t);

} // namespace hx::netchain
