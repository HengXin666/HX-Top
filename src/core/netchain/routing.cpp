#include "routing.h"

#include <QHostAddress>

#include <algorithm>

namespace hx::netchain {
namespace {

constexpr int kActToTable = 1;
constexpr int kActGoto = 2;
constexpr int kActNop = 3;
constexpr int kRtnUnicast = 1;
constexpr int kRtnLocal = 2;
constexpr int kRtnThrow = 9;
constexpr quint32 kTableLocal = 255;

bool selectorMatches(const RouteRule &r, const Packet &p) {
    if (r.family != p.family)
        return false;
    if (!r.iif.isEmpty() && r.iif != QLatin1String("lo"))
        return false;
    if (!r.oif.isEmpty())
        return false;
    if (r.srcLen && !inPrefix(p.src, r.src, r.srcLen))
        return false;
    if (r.dstLen && !inPrefix(p.dst, r.dst, r.dstLen))
        return false;
    if (r.fwmask && (p.mark & r.fwmask) != (r.fwmark & r.fwmask))
        return false;
    if (r.dportHi && (p.dport < r.dportLo || p.dport > r.dportHi))
        return false;
    return true;
}

// Longest prefix match in one table; -1 prefix when nothing matched.
const Route *tableLookup(const QList<Route> &routes, quint32 table, const Packet &p) {
    const Route *best = nullptr;
    for (const Route &rt : routes) {
        if (rt.table != table || rt.family != p.family)
            continue;
        if (rt.dstLen && !inPrefix(p.dst, rt.dst, rt.dstLen))
            continue;
        if (p.boundIf && rt.oif && rt.oif != p.boundIf && rt.type == kRtnUnicast)
            continue;
        if (!best || rt.dstLen > best->dstLen || (rt.dstLen == best->dstLen && rt.metric < best->metric))
            best = &rt;
    }
    return best;
}

} // namespace

bool inPrefix(const QString &ip, const QString &net, int len) {
    const QHostAddress a(ip), n(net);
    if (a.isNull() || n.isNull())
        return false;
    return a.isInSubnet(n, len);
}

RouteResult routeLookup(const QList<RouteRule> &rules, const QList<Route> &routes, const Packet &p) {
    QList<const RouteRule *> order;
    for (const RouteRule &r : rules)
        if (r.family == p.family)
            order.push_back(&r);
    std::stable_sort(order.begin(), order.end(),
                     [](const RouteRule *a, const RouteRule *b) { return a->priority < b->priority; });
    RouteResult res;
    for (int i = 0; i < order.size(); ++i) {
        const RouteRule &r = *order[i];
        if (selectorMatches(r, p) == r.invert)
            continue;
        if (r.action == kActNop)
            continue;
        if (r.action == kActGoto) {
            while (i + 1 < order.size() && order[i + 1]->priority < r.gotoPriority)
                ++i;
            continue;
        }
        if (r.action != kActToTable)
            return res; // blackhole, unreachable, prohibit
        const Route *rt = tableLookup(routes, r.table, p);
        if (!rt || rt->type == kRtnThrow)
            continue;
        if (r.suppressPrefixlen >= 0 && rt->dstLen <= r.suppressPrefixlen)
            continue;
        res.found = rt->type == kRtnUnicast || rt->type == kRtnLocal;
        res.local = rt->type == kRtnLocal || r.table == kTableLocal;
        res.oif = rt->oif;
        res.table = r.table;
        res.rulePriority = r.priority;
        return res;
    }
    return res;
}

} // namespace hx::netchain
