// Snapshot <-> JSON for recorded fixtures (`net chains --snapshot-out / --snapshot-in`).
#include "json.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>

namespace hx::netchain {
namespace {

template <typename T> QJsonArray uints(const QList<T> &v) {
    QJsonArray a;
    for (T i : v)
        a.push_back(qint64(i));
    return a;
}

QJsonObject socketJson(const Socket &so) {
    return {{"p", so.proto == Proto::Tcp ? "tcp" : "udp"},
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
            {"pid", so.pid},
            {"bif", so.boundIf},
            {"mark", qint64(so.mark)},
            {"markKnown", so.markKnown}};
}

Socket socketFrom(const QJsonObject &j) {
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
    so.boundIf = j["bif"].toInt();
    so.mark = quint32(j["mark"].toInteger());
    so.markKnown = j["markKnown"].toBool();
    return so;
}

QJsonObject procJson(const Proc &p) {
    return {{"pid", p.pid},       {"comm", p.comm},
            {"exe", p.exe},       {"cmdline", QJsonArray::fromStringList(p.cmdline)},
            {"cpu", p.cpuPct},    {"rssKb", qint64(p.rssKb)},
            {"ppid", p.ppid},     {"uid", qint64(p.uid)},
            {"parent", p.parent}, {"tunIfs", QJsonArray::fromStringList(p.tunIfs)}};
}

QStringList strings(const QJsonValue &v) {
    QStringList out;
    for (const auto &x : v.toArray())
        out.push_back(x.toString());
    return out;
}

Proc procFrom(const QJsonObject &j) {
    Proc p;
    p.pid = j["pid"].toInt();
    p.comm = j["comm"].toString();
    p.exe = j["exe"].toString();
    p.cmdline = strings(j["cmdline"]);
    p.cpuPct = j["cpu"].toDouble(-1);
    p.rssKb = quint64(j["rssKb"].toInteger());
    p.ppid = j["ppid"].toInt();
    p.uid = quint32(j["uid"].toInteger());
    p.parent = j["parent"].toString();
    p.tunIfs = strings(j["tunIfs"]);
    return p;
}

QJsonObject connJson(const ApiConn &c) {
    return {{"net", c.network},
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
            {"down", qint64(c.down)}};
}

ApiConn connFrom(const QJsonObject &c) {
    ApiConn k;
    k.network = c["net"].toString();
    k.inbound = c["in"].toString();
    k.process = c["proc"].toString();
    k.processPath = c["path"].toString();
    k.host = c["host"].toString();
    k.dstIp = c["dst"].toString();
    k.srcIp = c["src"].toString();
    k.srcPort = quint16(c["sp"].toInt());
    k.dstPort = quint16(c["dp"].toInt());
    k.chains = strings(c["chains"]);
    k.rule = c["rule"].toString();
    k.rulePayload = c["payload"].toString();
    k.remoteDestination = c["remote"].toString();
    k.up = quint64(c["up"].toInteger());
    k.down = quint64(c["down"].toInteger());
    return k;
}

QJsonObject apiJson(const ProxyApi &m) {
    QJsonArray conns;
    for (const ApiConn &c : m.conns)
        conns.push_back(connJson(c));
    return {{"pid", m.pid},        {"controller", m.controller}, {"api", m.apiReadable},     {"apiError", m.apiError},
            {"mode", m.mode},      {"tun", m.tunEnabled},        {"tunDevice", m.tunDevice}, {"conns", conns},
            {"rateBps", m.rateBps}};
}

ProxyApi apiFrom(const QJsonObject &j) {
    ProxyApi m;
    m.pid = j["pid"].toInt();
    m.controller = j["controller"].toString();
    m.apiReadable = j["api"].toBool();
    m.apiError = j["apiError"].toString();
    m.mode = j["mode"].toString();
    m.tunEnabled = j["tun"].toBool();
    m.tunDevice = j["tunDevice"].toString();
    for (const auto &c : j["conns"].toArray())
        m.conns.push_back(connFrom(c.toObject()));
    m.rateBps = j["rateBps"].toDouble(-1);
    return m;
}

QJsonObject ruleJson(const RouteRule &r) {
    return {{"family", r.family},
            {"prio", qint64(r.priority)},
            {"table", qint64(r.table)},
            {"iif", r.iif},
            {"oif", r.oif},
            {"src", r.src},
            {"srcLen", r.srcLen},
            {"dst", r.dst},
            {"dstLen", r.dstLen},
            {"fwmark", qint64(r.fwmark)},
            {"fwmask", qint64(r.fwmask)},
            {"dportLo", r.dportLo},
            {"dportHi", r.dportHi},
            {"suppress", r.suppressPrefixlen},
            {"goto", qint64(r.gotoPriority)},
            {"invert", r.invert},
            {"action", r.action}};
}

RouteRule ruleFrom(const QJsonObject &j) {
    RouteRule r;
    r.family = j["family"].toInt(4);
    r.priority = quint32(j["prio"].toInteger());
    r.table = quint32(j["table"].toInteger());
    r.iif = j["iif"].toString();
    r.oif = j["oif"].toString();
    r.src = j["src"].toString();
    r.srcLen = j["srcLen"].toInt();
    r.dst = j["dst"].toString();
    r.dstLen = j["dstLen"].toInt();
    r.fwmark = quint32(j["fwmark"].toInteger());
    r.fwmask = quint32(j["fwmask"].toInteger());
    r.dportLo = quint16(j["dportLo"].toInt());
    r.dportHi = quint16(j["dportHi"].toInt());
    r.suppressPrefixlen = j["suppress"].toInt(-1);
    r.gotoPriority = quint32(j["goto"].toInteger());
    r.invert = j["invert"].toBool();
    r.action = j["action"].toInt();
    return r;
}

QJsonObject routeJson(const Route &r) {
    return {{"family", r.family}, {"table", qint64(r.table)}, {"dst", r.dst},    {"dstLen", r.dstLen},
            {"oif", r.oif},       {"type", r.type},           {"gw", r.gateway}, {"metric", qint64(r.metric)}};
}

Route routeFrom(const QJsonObject &j) {
    Route r;
    r.family = j["family"].toInt(4);
    r.table = quint32(j["table"].toInteger(254));
    r.dst = j["dst"].toString();
    r.dstLen = j["dstLen"].toInt();
    r.oif = j["oif"].toInt();
    r.type = j["type"].toInt(1);
    r.gateway = j["gw"].toString();
    r.metric = quint32(j["metric"].toInteger());
    return r;
}

QJsonObject ifaceJson(const Iface &f) {
    QJsonArray addrs;
    for (const IfAddr &a : f.addrs)
        addrs.push_back(QStringLiteral("%1/%2").arg(a.ip).arg(a.prefix));
    return {{"index", f.index}, {"name", f.name}, {"kind", f.kind}, {"up", f.up}, {"addrs", addrs}};
}

Iface ifaceFrom(const QJsonObject &j) {
    Iface f;
    f.index = j["index"].toInt();
    f.name = j["name"].toString();
    f.kind = j["kind"].toString();
    f.up = j["up"].toBool();
    for (const QString &a : strings(j["addrs"]))
        f.addrs.push_back({a.section(u'/', 0, 0), a.section(u'/', 1).toInt()});
    return f;
}

QJsonObject tunJson(const TunDevice &d) {
    return {{"name", d.name},         {"ifindex", d.ifindex},  {"up", d.up}, {"routeTables", uints(d.routeTables)},
            {"ownerPid", d.ownerPid}, {"ownerVia", d.ownerVia}};
}

TunDevice tunFrom(const QJsonObject &o) {
    TunDevice d;
    d.name = o["name"].toString();
    d.ifindex = o["ifindex"].toInt();
    d.up = o["up"].toBool();
    for (const auto &v : o["routeTables"].toArray())
        d.routeTables.push_back(quint32(v.toInteger()));
    d.ownerPid = o["ownerPid"].toInt();
    d.ownerVia = o["ownerVia"].toString();
    return d;
}

template <typename T, typename F> QJsonArray all(const T &list, F f) {
    QJsonArray a;
    for (const auto &x : list)
        a.push_back(f(x));
    return a;
}

} // namespace

QJsonObject snapshotToJson(const Snapshot &s) {
    return {{"tsMs", s.tsMs},
            {"intervalS", s.intervalS},
            {"sockets", all(s.sockets, socketJson)},
            {"procs", all(s.procs, procJson)},
            {"apis", all(s.apis, apiJson)},
            {"tuns", all(s.tuns, tunJson)},
            {"rules", all(s.rules, ruleJson)},
            {"routes", all(s.routes, routeJson)},
            {"ifaces", all(s.ifaces, ifaceJson)},
            {"snmp", QJsonObject{{"estabResets", qint64(s.snmp.estabResets)},
                                 {"outRsts", qint64(s.snmp.outRsts)},
                                 {"retransSegs", qint64(s.snmp.retransSegs)},
                                 {"attemptFails", qint64(s.snmp.attemptFails)}}}};
}

Snapshot snapshotFromJson(const QJsonObject &o) {
    Snapshot s;
    s.tsMs = o["tsMs"].toInteger();
    s.intervalS = o["intervalS"].toDouble();
    for (const auto &v : o["sockets"].toArray())
        s.sockets.push_back(socketFrom(v.toObject()));
    for (const auto &v : o["procs"].toArray()) {
        const Proc p = procFrom(v.toObject());
        s.procs.insert(p.pid, p);
    }
    for (const auto &v : o["apis"].toArray())
        s.apis.push_back(apiFrom(v.toObject()));
    for (const auto &v : o["tuns"].toArray())
        s.tuns.push_back(tunFrom(v.toObject()));
    for (const auto &v : o["rules"].toArray())
        s.rules.push_back(ruleFrom(v.toObject()));
    for (const auto &v : o["routes"].toArray())
        s.routes.push_back(routeFrom(v.toObject()));
    for (const auto &v : o["ifaces"].toArray())
        s.ifaces.push_back(ifaceFrom(v.toObject()));
    const QJsonObject sn = o["snmp"].toObject();
    s.snmp.estabResets = quint64(sn["estabResets"].toInteger());
    s.snmp.outRsts = quint64(sn["outRsts"].toInteger());
    s.snmp.retransSegs = quint64(sn["retransSegs"].toInteger());
    s.snmp.attemptFails = quint64(sn["attemptFails"].toInteger());
    return s;
}

Snapshot loadSnapshot(const QString &path, bool *ok) {
    QFile f(path);
    const bool opened = f.open(QIODevice::ReadOnly);
    if (ok)
        *ok = opened;
    return opened ? snapshotFromJson(QJsonDocument::fromJson(f.readAll()).object()) : Snapshot{};
}

} // namespace hx::netchain
