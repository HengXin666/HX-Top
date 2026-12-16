// Policy routing lookup (ip rule, then the routing tables), pure, for a locally sent packet.
#pragma once

#include "types.h"

namespace hx::netchain {

struct Packet {
    int family = 4;
    QString src;
    QString dst;
    quint16 dport = 0;
    quint32 mark = 0;
    int boundIf = 0; // SO_BINDTODEVICE: only routes through this interface match
};

struct RouteResult {
    bool found = false;
    bool local = false; // delivered to this machine
    int oif = 0;
    quint32 table = 0;
    quint32 rulePriority = 0;
};

// Walks the rules in priority order the way fib_rules does for a packet from a local socket (iif lo).
RouteResult routeLookup(const QList<RouteRule> &rules, const QList<Route> &routes, const Packet &p);

// Whether `ip` is inside `net`/`len`.
bool inPrefix(const QString &ip, const QString &net, int len);

} // namespace hx::netchain
