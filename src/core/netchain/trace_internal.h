// Shared by trace_links.cpp (sockets -> next hops) and trace_paths.cpp (next hops -> chains).
#pragma once

#include "trace.h"

#include <QSet>

namespace hx::netchain::detail {

struct Index {
    explicit Index(const Snapshot &snap);

    const Snapshot &s;
    QHash<QString, int> byTuple;  // "p|lip|lport|rip|rport" -> socket
    QHash<QString, int> listener; // "p|ip|port" -> socket (TCP LISTEN, UDP bound unconnected)
    QHash<QString, const Iface *> ifaceOfAddr;
    QHash<int, const Iface *> ifaceByIndex;
    QHash<QString, const Iface *> ifaceByName;
    QHash<QString, const TunDevice *> tunByName;
    QHash<int, const ProxyApi *> apiByPid;
    QHash<QString, QPair<int, const ApiConn *>> apiBySrc; // "srcIp|srcPort" -> (api pid, conn)

    bool isLocalAddr(const QString &ip) const;
    int listenerFor(char proto, const QString &ip, quint16 port) const;
    bool isAccepted(const Socket &so) const;
    Step resolve(const Socket &so) const;
};

QString procLabel(const Snapshot &s, int pid);
QString proto(const Socket &so);
QString endpoint(const QString &ip, quint16 port);
bool isDirectChain(const QStringList &chains);
QString chainText(const QStringList &chains);
QString ruleText(const ApiConn &k);

struct Graph {
    const Snapshot &s;
    const Index &ix;
    Trace t;
    QHash<int, const ApiConn *> conn; // outbound socket -> the API connection it is (in the next hop's API)
    QSet<QString> relays;             // nodes that carry others' traffic or hold a TUN
};

// Sockets -> links, API matches, unreadable sockets folded into their relay.
void buildLinks(Graph &g);

// Links -> chains.
void buildChains(Graph &g, const TraceLimits &lim);

} // namespace hx::netchain::detail
