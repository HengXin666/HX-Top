#include "routing.h"
#include "trace_internal.h"

#include <QHostAddress>

#include <algorithm>

namespace hx::netchain {
namespace detail {
namespace {

constexpr int kTcpListen = 10;
constexpr int kTcpTimeWait = 6;

QString tupleKey(const QString &p, const QString &lip, quint16 lp, const QString &rip, quint16 rp) {
    return p + u'|' + lip + u'|' + QString::number(lp) + u'|' + rip + u'|' + QString::number(rp);
}

QString listenKey(const QString &p, const QString &ip, quint16 port) {
    return p + u'|' + ip + u'|' + QString::number(port);
}

bool isLan(const QString &ip) {
    const QHostAddress a(ip);
    return a.isPrivateUse() || a.isLinkLocal() || a.isUniqueLocalUnicast() || a.isLoopback() || a.isMulticast() ||
           a.isBroadcast();
}

} // namespace

QString proto(const Socket &so) {
    return so.proto == Proto::Tcp ? QStringLiteral("tcp") : QStringLiteral("udp");
}

QString endpoint(const QString &ip, quint16 port) {
    return ip.contains(u':') ? QStringLiteral("[%1]:%2").arg(ip).arg(port) : QStringLiteral("%1:%2").arg(ip).arg(port);
}

bool isDirectChain(const QStringList &chains) {
    return chains.isEmpty() || (chains.size() == 1 && chains.first() == QLatin1String("DIRECT"));
}

QString chainText(const QStringList &chains) {
    QStringList r = chains;
    std::reverse(r.begin(), r.end());
    return r.join(QStringLiteral(" > "));
}

QString ruleText(const ApiConn &k) {
    return k.rule + (k.rulePayload.isEmpty() ? QString() : u',' + k.rulePayload) + QStringLiteral(" → ") +
           (isDirectChain(k.chains) ? QStringLiteral("DIRECT") : chainText(k.chains));
}

// comm, with the parent's name when another process has the same comm.
QString procLabel(const Snapshot &s, int pid) {
    auto it = s.procs.constFind(pid);
    if (it == s.procs.cend() || it->comm.isEmpty())
        return QStringLiteral("pid %1").arg(pid);
    for (const Proc &o : s.procs)
        if (o.pid != pid && o.comm == it->comm)
            return it->parent.isEmpty() ? QStringLiteral("%1 (pid %2)").arg(it->comm).arg(pid)
                                        : QStringLiteral("%1 ← %2").arg(it->comm, it->parent);
    return it->comm;
}

Index::Index(const Snapshot &snap) : s(snap) {
    for (int i = 0; i < s.sockets.size(); ++i) {
        const Socket &so = s.sockets[i];
        const QString p = proto(so);
        if ((so.proto == Proto::Tcp && so.state == kTcpListen) || (so.proto == Proto::Udp && so.remotePort == 0))
            listener.insert(listenKey(p, so.localIp, so.localPort), i);
        else
            byTuple.insert(tupleKey(p, so.localIp, so.localPort, so.remoteIp, so.remotePort), i);
    }
    for (const Iface &f : s.ifaces) {
        ifaceByIndex.insert(f.index, &f);
        ifaceByName.insert(f.name, &f);
        for (const IfAddr &a : f.addrs)
            ifaceOfAddr.insert(a.ip, &f);
    }
    for (const TunDevice &d : s.tuns)
        tunByName.insert(d.name, &d);
    for (const ProxyApi &m : s.apis) {
        if (!m.apiReadable)
            continue;
        apiByPid.insert(m.pid, &m);
        for (const ApiConn &c : m.conns)
            apiBySrc.insert(c.srcIp + u'|' + QString::number(c.srcPort), {m.pid, &c});
    }
}

bool Index::isLocalAddr(const QString &ip) const {
    return QHostAddress(ip).isLoopback() || ifaceOfAddr.contains(ip);
}

int Index::listenerFor(char p, const QString &ip, quint16 port) const {
    const QString pr = p == 't' ? QStringLiteral("tcp") : QStringLiteral("udp");
    for (const QString &a : {ip, QStringLiteral("0.0.0.0"), QStringLiteral("::")}) {
        auto it = listener.constFind(listenKey(pr, a, port));
        if (it != listener.cend())
            return *it;
    }
    return -1;
}

// The server side of an accepted TCP connection: a listener of the same process holds its local port.
bool Index::isAccepted(const Socket &so) const {
    if (so.proto != Proto::Tcp)
        return false;
    const int l = listenerFor('t', so.localIp, so.localPort);
    return l >= 0 && (s.sockets[l].pid == so.pid || !s.sockets[l].pid || !so.pid);
}

Step Index::resolve(const Socket &so) const {
    Step st;
    if (isLocalAddr(so.remoteIp)) {
        st.kind = Step::Peer;
        st.via = endpoint(so.remoteIp, so.remotePort);
        auto it = byTuple.constFind(tupleKey(proto(so), so.remoteIp, so.remotePort, so.localIp, so.localPort));
        int peer = it != byTuple.cend() ? *it : -1;
        st.evidence = QStringLiteral("对端 socket (四元组反查)");
        if (peer < 0) {
            peer = listenerFor(so.proto == Proto::Tcp ? 't' : 'u', so.remoteIp, so.remotePort);
            st.evidence = QStringLiteral("监听 socket");
        }
        if (peer < 0) {
            st.kind = Step::Broken;
            st.reason = QStringLiteral("unknown_peer");
            st.detail =
                QStringLiteral("本机 %1 上找不到对端或监听的 socket (可能在别的网络命名空间, 或已关闭)").arg(st.via);
            return st;
        }
        st.to = nodeOf(s.sockets[peer]);
        if (!s.sockets[peer].pid)
            st.evidence += QStringLiteral(", 属于 uid %1, 读不到进程").arg(s.sockets[peer].uid);
        return st;
    }
    const Iface *byAddr = ifaceOfAddr.value(so.localIp);
    const Iface *out = nullptr;
    if (so.boundIf) {
        out = ifaceByIndex.value(so.boundIf);
        st.evidence = QStringLiteral("socket 绑定了网卡 (SO_BINDTODEVICE)");
    } else if (byAddr && byAddr->kind == QLatin1String("tun")) {
        out = byAddr;
        st.evidence = QStringLiteral("源地址 %1 属于 %2").arg(so.localIp, byAddr->name);
    } else {
        Packet p;
        p.family = so.family;
        p.src = so.localIp;
        p.dst = so.remoteIp;
        p.dport = so.remotePort;
        p.mark = so.mark;
        const RouteResult r = routeLookup(s.rules, s.routes, p);
        const Iface *routed = r.found ? ifaceByIndex.value(r.oif) : nullptr;
        if (routed && routed == byAddr) {
            out = routed;
            st.evidence = QStringLiteral("源地址 %1 与策略路由 (优先级 %2, 表 %3) 一致")
                              .arg(so.localIp)
                              .arg(r.rulePriority)
                              .arg(r.table);
        } else if (routed) {
            out = routed;
            st.inferred = !so.markKnown;
            st.evidence = QStringLiteral("按策略路由推算 (优先级 %1, 表 %2)%3")
                              .arg(r.rulePriority)
                              .arg(r.table)
                              .arg(so.markKnown ? QString() : QStringLiteral(", fwmark 读不到按 0 算"));
        } else if (byAddr) {
            out = byAddr;
            st.inferred = true;
            st.evidence = QStringLiteral("按源地址 %1, 路由表里查不到").arg(so.localIp);
        }
    }
    if (!out) {
        st.kind = Step::Broken;
        st.reason = QStringLiteral("no_route");
        st.detail = QStringLiteral("源地址 %1 不属于任何网卡, 路由也查不到出口").arg(so.localIp);
        return st;
    }
    st.iface = out->name;
    st.via = out->name;
    if (out->kind == QLatin1String("tun")) {
        st.kind = Step::Tun;
        const TunDevice *d = tunByName.value(out->name);
        if (!d || !d->ownerPid) {
            st.kind = Step::Broken;
            st.reason = QStringLiteral("tun_owner_unknown");
            st.detail =
                QStringLiteral("流量进入 TUN %1, 读不到持有它的进程 (fd 无权读取, 也没有控制接口认领)").arg(out->name);
            return st;
        }
        st.to = QStringLiteral("pid:%1").arg(d->ownerPid);
        st.evidence += d->ownerVia == QLatin1String("fd")
                           ? QStringLiteral("; pid %1 持有 %2 的 fd").arg(d->ownerPid).arg(out->name)
                           : QStringLiteral("; pid %1 的控制接口报告它开着 %2").arg(d->ownerPid).arg(out->name);
        return st;
    }
    st.kind = Step::Egress;
    st.tail =
        out->kind == QLatin1String("bridge") || isLan(so.remoteIp) ? QStringLiteral("lan") : QStringLiteral("internet");
    return st;
}

namespace {

void addNode(Graph &g, const QString &id) {
    if (g.t.nodes.contains(id))
        return;
    NodeInfo n;
    n.id = id;
    if (id.startsWith(QLatin1String("pid:"))) {
        n.pid = id.mid(4).toInt();
        const Proc p = g.s.procs.value(n.pid);
        n.uid = p.uid;
        n.label = procLabel(g.s, n.pid);
        n.detail = QStringLiteral("pid %1").arg(n.pid) + (p.exe.isEmpty() ? QString() : QStringLiteral(" · ") + p.exe) +
                   (p.parent.isEmpty() ? QString() : QStringLiteral(" · 由 %1 启动").arg(p.parent));
    } else if (id.startsWith(QLatin1String("uid:"))) {
        n.uid = id.mid(4).toUInt();
        n.label = QStringLiteral("uid %1 的进程").arg(n.uid);
        n.detail = QStringLiteral("socket 属于 uid %1, 无权读取它属于哪个进程").arg(n.uid);
    } else {
        n.label = QStringLiteral("外部来源 %1").arg(id.mid(4));
        n.detail = QStringLiteral("代理 API 报告的来源地址, 不是本机进程的 socket");
    }
    g.t.nodes.insert(id, n);
}

QString linkKey(const Step &st) {
    return QString::number(st.kind) + u'|' + st.to + u'|' + st.iface + u'|' + st.tail + u'|' + st.reason + u'|' +
           (st.inferred ? u'1' : u'0') + u'|' + st.evidence.section(u';', 0, 0);
}

void addToLink(Graph &g, const QString &from, const Step &st, int sock) {
    QList<Link> &links = g.t.out[from];
    const QString key = linkKey(st);
    Link *l = nullptr;
    for (Link &x : links)
        if (linkKey(x.step) == key)
            l = &x;
    if (!l) {
        links.push_back({from, st, {}, 0, 0, 0});
        l = &links.last();
    }
    if (sock >= 0) {
        l->sockets.push_back(sock);
        const Socket &so = g.s.sockets[sock];
        if (g.s.intervalS > 0)
            l->rateBps += double(so.deltaBytes) / g.s.intervalS;
        l->bytes += so.bytesAcked + so.bytesReceived;
    } else {
        l->apiConns++;
    }
}

struct Pending {
    int sock;
    QString from;
    Step step;
};

// An unreadable socket of uid U belongs to the one relay of uid U whose own sockets are all unreadable. With a
// readable API only sockets it vouches for move (a dialled or destination address, a flow it lists, the TUN);
// without one, all of them do, marked inferred. The rest stay on "uid:U".
void foldUnreadable(Graph &g, QList<Pending> &pending) {
    QSet<QString> readable;
    for (const Pending &p : pending)
        if (!p.from.startsWith(QLatin1String("uid:")))
            readable.insert(p.from);
    QHash<quint32, QStringList> owners;
    for (const QString &r : std::as_const(g.relays))
        if (r.startsWith(QLatin1String("pid:")) && !readable.contains(r))
            owners[g.s.procs.value(r.mid(4).toInt()).uid] << r;
    QHash<QString, QSet<QString>> vouched; // owner -> addresses its API dialled or was asked for
    for (auto it = owners.cbegin(); it != owners.cend(); ++it)
        if (it->size() == 1)
            if (const ProxyApi *m = g.ix.apiByPid.value(it->first().mid(4).toInt()))
                for (const ApiConn &c : m->conns)
                    vouched[it->first()] << c.remoteDestination << c.dstIp;
    for (Pending &p : pending) {
        const QString side = p.from.startsWith(QLatin1String("uid:")) ? p.from : p.step.to;
        if (!side.startsWith(QLatin1String("uid:")))
            continue;
        const QStringList cand = owners.value(side.mid(4).toUInt());
        if (cand.size() != 1)
            continue;
        const QString owner = cand.first();
        const bool api = g.ix.apiByPid.contains(owner.mid(4).toInt());
        const Socket &so = g.s.sockets[p.sock];
        if (p.from == side) {
            const bool listedAddr = api && vouched[owner].contains(so.remoteIp);
            if (api && !listedAddr && p.step.kind != Step::Tun)
                continue;
            p.from = owner;
            p.step.inferred = p.step.inferred || !listedAddr;
            p.step.evidence =
                (listedAddr ? QStringLiteral("socket 属于 uid %1, 不可读; 它的目标在 %2 的代理 API 里")
                            : QStringLiteral("socket 属于 uid %1, 不可读; 归到同 uid 且不可读的中转进程 %2"))
                    .arg(side.mid(4), g.t.nodes.value(owner).label) +
                QStringLiteral("; ") + p.step.evidence;
        } else {
            const bool listed = g.conn.contains(p.sock);
            if (api && !listed)
                continue;
            p.step.to = owner;
            p.step.inferred = p.step.inferred || !listed;
            p.step.evidence += listed
                                   ? QStringLiteral("; %1 的代理 API 列出了这条连接").arg(g.t.nodes.value(owner).label)
                                   : QStringLiteral("; 按 uid 归到 %1").arg(g.t.nodes.value(owner).label);
        }
    }
}

} // namespace

void buildLinks(Graph &g) {
    const Index &ix = g.ix;
    QList<Pending> pending;
    for (int i = 0; i < g.s.sockets.size(); ++i) {
        const Socket &so = g.s.sockets[i];
        if (so.remotePort == 0 || !so.inode ||
            (so.proto == Proto::Tcp && (so.state == kTcpListen || so.state == kTcpTimeWait)))
            continue;
        if (ix.isAccepted(so))
            continue;
        const QString from = nodeOf(so);
        const Step st = ix.resolve(so);
        QString target = endpoint(so.remoteIp, so.remotePort);
        if (!st.to.isEmpty()) {
            // The flow as the next hop's API lists it; an unreadable peer socket of the API's uid counts too.
            auto m = ix.apiBySrc.constFind(so.localIp + u'|' + QString::number(so.localPort));
            const bool mine =
                m != ix.apiBySrc.cend() &&
                (QStringLiteral("pid:%1").arg(m->first) == st.to ||
                 (st.to.startsWith(QLatin1String("uid:")) && g.s.procs.value(m->first).uid == st.to.mid(4).toUInt()));
            if (mine) {
                g.conn.insert(i, m->second);
                g.t.ruleOf.insert(i, ruleText(*m->second));
                target = m->second->host.isEmpty() ? endpoint(m->second->dstIp, m->second->dstPort) : m->second->host;
            }
            if (st.to != from)
                g.relays.insert(st.to);
        }
        g.t.target.insert(i, target);
        pending.push_back({i, from, st});
    }
    for (const TunDevice &d : g.s.tuns)
        if (d.ownerPid)
            g.relays.insert(QStringLiteral("pid:%1").arg(d.ownerPid));
    for (const QString &r : std::as_const(g.relays))
        addNode(g, r);
    foldUnreadable(g, pending);
    for (const Pending &p : std::as_const(pending)) {
        addNode(g, p.from);
        if (!p.step.to.isEmpty()) {
            addNode(g, p.step.to);
            if (p.step.to != p.from)
                g.t.inbound[p.step.to]++;
        }
        g.t.outbound.push_back(p.sock);
        g.t.headOf.insert(p.sock, p.from);
        g.t.nextOf.insert(p.sock, p.step.to.isEmpty() ? p.step.via : g.t.nodes.value(p.step.to).label);
        addToLink(g, p.from, p.step, p.sock);
    }
    // Flows a TUN holder's API lists from sources that are not sockets here (containers, other hosts).
    QSet<const ApiConn *> matched;
    for (const ApiConn *c : std::as_const(g.conn))
        matched.insert(c);
    for (const TunDevice &d : g.s.tuns) {
        const ProxyApi *m = ix.apiByPid.value(d.ownerPid);
        if (!m)
            continue;
        for (const ApiConn &c : m->conns) {
            if (matched.contains(&c) || c.srcIp.isEmpty() || ix.isLocalAddr(c.srcIp))
                continue;
            const QString from = QStringLiteral("src:") + c.srcIp;
            addNode(g, from);
            Step st;
            st.kind = Step::Tun;
            st.to = QStringLiteral("pid:%1").arg(d.ownerPid);
            st.iface = d.name;
            st.via = d.name;
            st.evidence = QStringLiteral("pid %1 的代理 API 列出这条连接, 来源不是本机 socket").arg(d.ownerPid);
            for (const Iface &f : g.s.ifaces)
                for (const IfAddr &a : f.addrs)
                    if (inPrefix(c.srcIp, a.ip, a.prefix))
                        g.t.nodes[from].detail = QStringLiteral("来自 %1 网段 (%2/%3), 经转发进入 %4")
                                                     .arg(f.name, a.ip)
                                                     .arg(a.prefix)
                                                     .arg(d.name);
            addToLink(g, from, st, -1);
            g.t.inbound[st.to]++;
        }
    }
    // Nodes left without any link (a uid whose sockets all moved) are not part of the graph.
    for (auto it = g.t.nodes.begin(); it != g.t.nodes.end();)
        it =
            it.key().startsWith(QLatin1String("uid:")) && !g.t.out.contains(it.key()) && !g.t.inbound.contains(it.key())
                ? g.t.nodes.erase(it)
                : std::next(it);
}

} // namespace detail

QString nodeOf(const Socket &so) {
    return so.pid ? QStringLiteral("pid:%1").arg(so.pid) : QStringLiteral("uid:%1").arg(so.uid);
}

Step resolveSocket(const Snapshot &s, int socketIndex) {
    return detail::Index(s).resolve(s.sockets[socketIndex]);
}

} // namespace hx::netchain
