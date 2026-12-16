// Kernel socket and policy-routing state over netlink, no subprocesses.
#pragma once

#include "types.h"

namespace hx::netchain {

// All TCP and UDP sockets, IPv4 and IPv6, with tcp_info for TCP.
bool dumpSockets(QList<Socket> &out, QString *error = nullptr);

// IPv4 and IPv6 policy rules (ip rule).
bool dumpRouteRules(QList<RouteRule> &out, QString *error = nullptr);

// Every route of every table, IPv4 and IPv6.
QList<Route> dumpRoutes();

// The default routes among `routes`.
QList<DefaultRoute> defaultRoutes(const QList<Route> &routes);

// Every default route in every table, IPv4 and IPv6, with its gateway and metric.
QList<DefaultRoute> dumpDefaultRoutes();

// Tables whose default route leaves through interface `ifindex`.
QList<quint32> defaultRouteTablesVia(int ifindex, const QList<Route> &routes);

// Every interface address, also grouped by ifindex.
QList<IfAddr> dumpAddrs(QHash<int, QList<IfAddr>> &byIndex);

} // namespace hx::netchain
