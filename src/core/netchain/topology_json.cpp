#include "topology.h"

#include "core/json.h"

#include <cmath>
#include <optional>

namespace hx::netchain {
namespace {

std::string u8(const QString &s) {
    return s.toStdString();
}
std::optional<double> rate(double v) {
    if (v < 0)
        return std::nullopt;
    return std::round(v);
}

} // namespace

std::string topologyJson(const Topology &t) {
    json::Writer w;
    w.beginObject()
        .field("schema", "hx-top/1")
        .field("tsMs", (long long)t.tsMs)
        .field("intervalS", std::round(t.intervalS * 1000) / 1000)
        .field("uplink", u8(t.uplink))
        .field("totalSockets", t.totalSockets)
        .field("programsShown", t.programsShown)
        .field("programsTotal", t.programsTotal);
    w.key("warnings").beginArray();
    for (const TopoWarning &x : t.warnings)
        w.beginObject()
            .field("kind", u8(x.kind))
            .field("severity", u8(x.severity))
            .field("title", u8(x.title))
            .endObject();
    w.endArray().key("nodes").beginArray();
    for (const TopoNode &n : t.nodes) {
        w.beginObject()
            .field("id", u8(n.id))
            .field("kind", u8(n.kind))
            .field("label", u8(n.label))
            .field("sub", u8(n.sub))
            .field("up", n.up)
            .field("warn", n.warn)
            .field("rxBps", rate(n.rxBps))
            .field("txBps", rate(n.txBps))
            .field("rateBps", rate(n.rateBps))
            .field("conns", n.conns)
            .field("layer", n.layer)
            .field("order", n.order);
        w.key("ports").beginArray();
        for (quint16 p : n.ports)
            w.value(unsigned(p));
        w.endArray().key("detail").beginArray();
        for (const QString &d : n.detail)
            w.value(u8(d));
        w.endArray().endObject();
    }
    w.endArray().key("edges").beginArray();
    for (const TopoEdge &e : t.edges)
        w.beginObject()
            .field("from", u8(e.from))
            .field("to", u8(e.to))
            .field("kind", u8(e.kind))
            .field("up", e.up)
            .field("bps", rate(e.bps))
            .field("conns", e.conns)
            .field("loop", e.loop)
            .field("state", u8(e.state))
            .endObject();
    w.endArray().endObject();
    return w.take();
}

} // namespace hx::netchain
