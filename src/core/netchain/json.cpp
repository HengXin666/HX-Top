#include "json.h"

#include "core/json.h"

#include <cmath>
#include <optional>

namespace hx::netchain {
namespace {

std::string u8(const QString &s) {
    return s.toStdString();
}
std::optional<double> opt(double v, int digits = 1) {
    if (v < 0)
        return std::nullopt;
    const double p = std::pow(10.0, digits);
    return std::round(v * p) / p;
}
void ints(json::Writer &w, std::string_view k, const QList<int> &v) {
    w.key(k).beginArray();
    for (int i : v)
        w.value(i);
    w.endArray();
}
void strings(json::Writer &w, std::string_view k, const QStringList &v) {
    w.key(k).beginArray();
    for (const QString &s : v)
        w.value(u8(s));
    w.endArray();
}

void hopJson(json::Writer &w, const Hop &h) {
    w.beginObject().field("kind", u8(h.kind)).field("label", u8(h.label)).field("detail", u8(h.detail));
    if (h.pid)
        w.field("pid", h.pid);
    w.field("via", u8(h.via)).field("inferred", h.inferred).field("evidence", u8(h.evidence)).endObject();
}

// head, hops, tail, status (ok / broken{lastHop, reason, detail} / loop{returnsTo, cycle}).
void chainJson(json::Writer &w, const Chain &c) {
    w.beginObject().field("status", u8(c.status)).key("head");
    w.beginObject().field("id", u8(c.head)).field("label", u8(c.hops.value(0).label));
    if (c.hops.value(0).pid)
        w.field("pid", c.hops.value(0).pid);
    w.endObject().key("hops").beginArray();
    for (const Hop &h : c.hops)
        hopJson(w, h);
    w.endArray().key("tail");
    if (c.status == QLatin1String("ok"))
        hopJson(w, c.hops.last());
    else
        w.null();
    if (c.status == QLatin1String("broken")) {
        w.key("broken").beginObject().key("lastHop");
        hopJson(w, c.hops.value(c.hops.size() - 2, c.hops.first()));
        w.field("reason", u8(c.reason.section(u':', 0, 0))).field("detail", u8(c.reason.section(u':', 1))).endObject();
    }
    if (c.status == QLatin1String("loop")) {
        w.key("loop").beginObject().key("returnsTo");
        hopJson(w, c.hops.value(c.returnsTo));
        w.field("returnsToIndex", c.returnsTo).key("cycle").beginArray();
        for (int i = c.returnsTo; i < c.hops.size(); ++i)
            w.value(u8(c.hops[i].label));
        w.endArray().endObject();
    }
    w.field("conns", c.conns)
        .field("bytes", (unsigned long long)c.bytes)
        .field("rateBps", opt(c.rateBps, 0))
        .field("rule", u8(c.rule))
        .field("inferred", c.inferred);
    strings(w, "targets", c.targets);
    w.endObject();
}

} // namespace

std::string reportJson(const Report &r, const QList<Nic> &nics) {
    json::Writer w;
    w.beginObject()
        .field("schema", "hx-top/1")
        .field("tsMs", (long long)r.tsMs)
        .field("intervalS", opt(r.intervalS, 2));
    w.field("totalSockets", r.totalSockets).field("unresolvedSockets", r.unresolvedSockets);
    w.key("warnings").beginArray();
    for (const Warning &x : r.warnings) {
        w.beginObject()
            .field("kind", u8(x.kind))
            .field("severity", u8(x.severity))
            .field("title", u8(x.title))
            .field("detail", u8(x.detail));
        ints(w, "pids", x.pids);
        w.endObject();
    }
    w.endArray().key("proxies").beginArray();
    for (const ProxySummary &p : r.proxies)
        w.beginObject()
            .field("pid", p.pid)
            .field("name", u8(p.name))
            .field("controller", u8(p.controller))
            .field("apiReadable", p.apiReadable)
            .field("mode", u8(p.mode))
            .field("tun", u8(p.tun))
            .field("conns", p.conns)
            .field("cpuPct", opt(p.cpuPct))
            .field("rateBps", opt(p.rateBps, 0))
            .field("capturedBy", u8(p.capturedBy))
            .field("inbound", p.inbound)
            .endObject();
    w.endArray().key("tuns").beginArray();
    for (const TunDevice &d : r.tuns) {
        w.beginObject()
            .field("name", u8(d.name))
            .field("ifindex", d.ifindex)
            .field("up", d.up)
            .key("routeTables")
            .beginArray();
        for (quint32 t : d.routeTables)
            w.value((unsigned)t);
        w.endArray().field("ownerPid", d.ownerPid).field("ownerVia", u8(d.ownerVia)).endObject();
    }
    w.endArray().key("chains").beginArray();
    for (const Chain &c : r.chains)
        chainJson(w, c);
    w.endArray().key("groups").beginArray();
    for (const ProcGroup &g : r.groups) {
        w.beginObject().field("name", u8(g.name)).field("exe", u8(g.exe));
        ints(w, "pids", g.pids);
        w.field("conns", g.conns)
            .field("tcp", g.tcp)
            .field("udp", g.udp)
            .field("closeWait", g.closeWait)
            .field("synSent", g.synSent)
            .field("retrans", (unsigned)g.retrans)
            .field("socketsWithRetrans", g.socketsWithRetrans)
            .field("avgRttMs", opt(g.avgRttMs))
            .field("rateBps", opt(g.rateBps, 0))
            .key("chains")
            .beginArray();
        for (const Chain &c : g.chains)
            chainJson(w, c);
        w.endArray().endObject();
    }
    w.endArray().key("hosts").beginArray();
    for (const HostRow &h : r.hosts) {
        w.beginObject().field("host", u8(h.host)).field("conns", h.conns);
        strings(w, "procs", h.procs);
        w.field("via", u8(h.via)).field("retrans", (unsigned)h.retrans).field("rttMs", opt(h.rttMs)).endObject();
    }
    w.endArray().key("nics").beginArray();
    for (const Nic &n : nics)
        w.beginObject()
            .field("name", u8(n.name))
            .field("kind", u8(n.kind))
            .field("up", n.up)
            .field("rxBps", opt(n.rxBps, 0))
            .field("txBps", opt(n.txBps, 0))
            .field("rxBytes", (unsigned long long)n.rxBytes)
            .field("txBytes", (unsigned long long)n.txBytes)
            .endObject();
    w.endArray().endObject();
    return w.take();
}

} // namespace hx::netchain
