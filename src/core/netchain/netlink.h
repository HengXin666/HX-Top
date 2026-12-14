// Kernel socket and policy-routing state over netlink, no subprocesses.
#pragma once

#include "types.h"

namespace hx::netchain {

// All TCP and UDP sockets, IPv4 and IPv6, with tcp_info for TCP.
bool dumpSockets(QList<Socket> &out, QString *error = nullptr);

// IPv4 and IPv6 policy rules (ip rule).
bool dumpRouteRules(QList<RouteRule> &out, QString *error = nullptr);

// Routing tables whose default route leaves through interface `ifindex`.
QList<quint32> defaultRouteTablesVia(int ifindex);

// Every default route in every table, IPv4 and IPv6, with its gateway and metric.
QList<DefaultRoute> dumpDefaultRoutes();

} // namespace hx::netchain
