#include "json.h"

#include "core/json.h"

#include <QJsonArray>

#include <cmath>
#include <optional>

namespace hx::netchain {
namespace {

template <typename T> QJsonArray uints(const QList<T> &v) {
    QJsonArray a;
    for (T i : v)
        a.push_back(qint64(i));
    return a;
}

QJsonObject tunJson(const TunDevice &d) {
    return {{"name", d.name},
            {"ifindex", d.ifindex},
            {"up", d.up},
            {"routeTables", uints(d.routeTables)},
            {"capturesLocal", d.capturesLocal},
            {"exemptMarks", uints(d.exemptMarks)}};
}
TunDevice tunFrom(const QJsonObject &o) {
    TunDevice d;
    d.name = o["name"].toString();
    d.ifindex = o["ifindex"].toInt();
    d.up = o["up"].toBool();
    for (const auto &v : o["routeTables"].toArray())
        d.routeTables.push_back(quint32(v.toInteger()));
    d.capturesLocal = o["capturesLocal"].toBool();
    for (const auto &v : o["exemptMarks"].toArray())
        d.exemptMarks.push_back(quint32(v.toInteger()));
    return d;
}

} // namespace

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

} // namespace

std::string reportJson(const Report &r, const QList<Nic> &nics) {
    json::Writer w;
    w.beginObject()
        .field("schema", "hx-top/1")
        .field("tsMs", (long long)r.tsMs)
        .field("intervalS", opt(r.intervalS, 2));
    w.field("totalSockets", r.totalSockets).field("unresolvedSockets", r.unresolvedSockets);
    w.key("mihomoDirectRule");
    if (r.mihomoDirectRule < 0)
        w.null();
    else
        w.value(r.mihomoDirectRule == 1);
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
            .field("ruleCount", p.ruleCount)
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
        w.endArray().field("capturesLocal", d.capturesLocal).key("exemptMarks").beginArray();
        for (quint32 m : d.exemptMarks)
            w.value((unsigned)m);
        w.endArray().endObject();
    }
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
        for (const Chain &c : g.chains) {
            w.beginObject().key("hops").beginArray();
            for (const Hop &h : c.hops)
                w.beginObject()
                    .field("kind", u8(h.kind))
                    .field("label", u8(h.label))
                    .field("detail", u8(h.detail))
                    .endObject();
            w.endArray()
                .field("conns", c.conns)
                .field("bytes", (unsigned long long)c.bytes)
                .field("rule", u8(c.rule))
                .endObject();
        }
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

QJsonObject snapshotToJson(const Snapshot &s) {
    QJsonArray socks;
    for (const Socket &so : s.sockets)
        socks.push_back(QJsonObject{{"p", so.proto == Proto::Tcp ? "tcp" : "udp"},
                                    {"f", so.family},
                                    {"st", so.state},
                                    {"l", so.localIp},
                                    {"lp", so.localPort},
                                    {"r", so.remoteIp},
                                    {"rp", so.remotePort},
                                    {"ino", qint64(so.inode)},
                                    {"uid", qint64(so.uid)},
                                    {"retrans", qint64(so.retrans)},
                                    {"rtt", qint64(so.rttUs)},
                                    {"db", qint64(so.deltaBytes)},
                                    {"pid", so.pid}});
    QJsonArray procs;
    for (const Proc &p : s.procs)
        procs.push_back(QJsonObject{{"pid", p.pid},
                                    {"comm", p.comm},
                                    {"exe", p.exe},
                                    {"cmdline", QJsonArray::fromStringList(p.cmdline)},
                                    {"cpu", p.cpuPct},
                                    {"rssKb", qint64(p.rssKb)}});
    QJsonArray proxies;
    for (const MihomoInstance &m : s.proxies) {
        QJsonArray conns;
        for (const MihomoConn &c : m.conns)
            conns.push_back(QJsonObject{{"net", c.network},
                                        {"in", c.inbound},
                                        {"proc", c.process},
                                        {"path", c.processPath},
                                        {"host", c.host},
                                        {"dst", c.dstIp},
                                        {"src", c.srcIp},
                                        {"sp", c.srcPort},
                                        {"dp", c.dstPort},
                                        {"chains", QJsonArray::fromStringList(c.chains)},
                                        {"rule", c.rule},
                                        {"payload", c.rulePayload},
                                        {"remote", c.remoteDestination},
                                        {"up", qint64(c.up)},
                                        {"down", qint64(c.down)}});
        QJsonArray rules;
        for (const MihomoRule &r : m.rules)
            rules.push_back(QJsonObject{{"type", r.type}, {"payload", r.payload}, {"proxy", r.proxy}});
        proxies.push_back(QJsonObject{{"pid", m.pid},
                                      {"name", m.name},
                                      {"config", m.configPath},
                                      {"controller", m.controller},
                                      {"api", m.apiReadable},
                                      {"apiError", m.apiError},
                                      {"mode", m.mode},
                                      {"tun", m.tunEnabled},
                                      {"tunDevice", m.tunDevice},
                                      {"autoRoute", m.tunAutoRoute},
                                      {"routingMark", qint64(m.routingMark)},
                                      {"iface", m.interfaceName},
                                      {"ports", uints(m.listenPorts)},
                                      {"conns", conns},
                                      {"rules", rules},
                                      {"ruleCount", m.ruleCount},
                                      {"rateBps", m.rateBps}});
    }
    QJsonArray tuns;
    for (const TunDevice &d : s.tuns)
        tuns.push_back(tunJson(d));
    return {{"tsMs", s.tsMs},
            {"intervalS", s.intervalS},
            {"sockets", socks},
            {"procs", procs},
            {"proxies", proxies},
            {"tuns", tuns},
            {"snmp", QJsonObject{{"estabResets", qint64(s.snmp.estabResets)},
                                 {"outRsts", qint64(s.snmp.outRsts)},
                                 {"retransSegs", qint64(s.snmp.retransSegs)},
                                 {"attemptFails", qint64(s.snmp.attemptFails)}}}};
}

Snapshot snapshotFromJson(const QJsonObject &o) {
    Snapshot s;
    s.tsMs = o["tsMs"].toInteger();
    s.intervalS = o["intervalS"].toDouble();
    for (const auto &v : o["sockets"].toArray()) {
        const QJsonObject j = v.toObject();
        Socket so;
        so.proto = j["p"].toString() == QLatin1String("udp") ? Proto::Udp : Proto::Tcp;
        so.family = j["f"].toInt(4);
        so.state = j["st"].toInt(1);
        so.localIp = j["l"].toString();
        so.localPort = quint16(j["lp"].toInt());
        so.remoteIp = j["r"].toString();
        so.remotePort = quint16(j["rp"].toInt());
        so.inode = quint64(j["ino"].toInteger());
        so.uid = quint32(j["uid"].toInteger());
        so.retrans = quint32(j["retrans"].toInteger());
        so.rttUs = quint32(j["rtt"].toInteger());
        so.deltaBytes = quint64(j["db"].toInteger());
        so.pid = j["pid"].toInt();
        s.sockets.push_back(so);
    }
    for (const auto &v : o["procs"].toArray()) {
        const QJsonObject j = v.toObject();
        Proc p;
        p.pid = j["pid"].toInt();
        p.comm = j["comm"].toString();
        p.exe = j["exe"].toString();
        for (const auto &a : j["cmdline"].toArray())
            p.cmdline.push_back(a.toString());
        p.cpuPct = j["cpu"].toDouble(-1);
        p.rssKb = quint64(j["rssKb"].toInteger());
        s.procs.insert(p.pid, p);
    }
    for (const auto &v : o["proxies"].toArray()) {
        const QJsonObject j = v.toObject();
        MihomoInstance m;
        m.pid = j["pid"].toInt();
        m.name = j["name"].toString();
        m.configPath = j["config"].toString();
        m.controller = j["controller"].toString();
        m.apiReadable = j["api"].toBool();
        m.apiError = j["apiError"].toString();
        m.mode = j["mode"].toString();
        m.tunEnabled = j["tun"].toBool();
        m.tunDevice = j["tunDevice"].toString();
        m.tunAutoRoute = j["autoRoute"].toBool();
        m.routingMark = quint32(j["routingMark"].toInteger());
        m.interfaceName = j["iface"].toString();
        for (const auto &p : j["ports"].toArray())
            m.listenPorts.push_back(quint16(p.toInt()));
        for (const auto &cv : j["conns"].toArray()) {
            const QJsonObject c = cv.toObject();
            MihomoConn k;
            k.network = c["net"].toString();
            k.inbound = c["in"].toString();
            k.process = c["proc"].toString();
            k.processPath = c["path"].toString();
            k.host = c["host"].toString();
            k.dstIp = c["dst"].toString();
            k.srcIp = c["src"].toString();
            k.srcPort = quint16(c["sp"].toInt());
            k.dstPort = quint16(c["dp"].toInt());
            for (const auto &h : c["chains"].toArray())
                k.chains.push_back(h.toString());
            k.rule = c["rule"].toString();
            k.rulePayload = c["payload"].toString();
            k.remoteDestination = c["remote"].toString();
            k.up = quint64(c["up"].toInteger());
            k.down = quint64(c["down"].toInteger());
            m.conns.push_back(k);
        }
        for (const auto &rv : j["rules"].toArray()) {
            const QJsonObject r = rv.toObject();
            m.rules.push_back({r["type"].toString(), r["payload"].toString(), r["proxy"].toString()});
        }
        m.ruleCount = j["ruleCount"].toInt();
        m.rateBps = j["rateBps"].toDouble(-1);
        s.proxies.push_back(m);
    }
    for (const auto &v : o["tuns"].toArray())
        s.tuns.push_back(tunFrom(v.toObject()));
    const QJsonObject sn = o["snmp"].toObject();
    s.snmp.estabResets = quint64(sn["estabResets"].toInteger());
    s.snmp.outRsts = quint64(sn["outRsts"].toInteger());
    s.snmp.retransSegs = quint64(sn["retransSegs"].toInteger());
    s.snmp.attemptFails = quint64(sn["attemptFails"].toInteger());
    return s;
}

} // namespace hx::netchain
