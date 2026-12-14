#include "topology.h"

#include <QHostAddress>
#include <QMap>
#include <QSet>

#include <algorithm>

namespace hx::netchain {
namespace {

constexpr int kTcpListen = 10;
constexpr quint32 kMainTable = 254;

QString ifId(const QString &name) {
    return QStringLiteral("if:") + name;
}

double sumRate(double a, double b) {
    return a < 0 && b < 0 ? -1 : std::max(a, 0.0) + std::max(b, 0.0);
}

// "1.2.3.4:443" or "2001:db8::1:443" -> the address part
QString ipOfTarget(const QString &target) {
    const int colon = target.lastIndexOf(u':');
    return colon > 0 ? target.left(colon) : target;
}

class Builder {
public:
    Builder(const Snapshot &s, const Report &r, const QList<Nic> &nics, const QList<DefaultRoute> &routes,
            const TopoLimits &lim)
        : s_(s), r_(r), nics_(nics), routes_(routes), lim_(lim) {}

    Topology run() {
        t_.tsMs = r_.tsMs;
        t_.intervalS = r_.intervalS;
        t_.totalSockets = r_.totalSockets;
        for (const Warning &w : r_.warnings)
            if (w.kind == QLatin1String("proxy_over_proxy") || w.kind == QLatin1String("loop")) {
                t_.warnings.push_back({w.kind, w.severity, w.title});
                if (w.kind == QLatin1String("loop"))
                    for (int pid : w.pids)
                        loopPids_.insert(pid);
            }
        for (const MihomoInstance &m : s_.proxies) {
            proxyByPid_.insert(m.pid, &m);
            if (m.tunEnabled)
                for (const TunDevice &d : s_.tuns)
                    if (d.name == m.tunDevice)
                        owner_ = &m;
        }
        interfaces();
        proxies();
        programs();
        finish();
        layoutTopology(t_);
        return t_;
    }

private:
    TopoNode &node(const QString &id) { return t_.nodes[index_.value(id)]; }
    bool has(const QString &id) const { return index_.contains(id); }
    TopoNode &add(TopoNode n) {
        index_.insert(n.id, int(t_.nodes.size()));
        t_.nodes.push_back(std::move(n));
        return t_.nodes.last();
    }
    void edge(const QString &from, const QString &to, const QString &kind, double bps, int conns, bool up = true,
              bool loop = false, const QString &state = {}) {
        if (!has(from) || !has(to) || from == to)
            return;
        const QString key = from + u'>' + to + u'>' + kind;
        auto it = edgeIndex_.constFind(key);
        if (it == edgeIndex_.cend()) {
            edgeIndex_.insert(key, int(t_.edges.size()));
            t_.edges.push_back({from, to, kind, up, bps, conns, loop, state});
            return;
        }
        TopoEdge &e = t_.edges[*it];
        e.bps = sumRate(e.bps, bps);
        e.conns += conns;
        e.up = e.up || up;
        e.loop = e.loop || loop;
    }

    void interfaces() {
        // Uplink: the main table's default route with the lowest metric that does not leave through a TUN.
        QHash<int, const Nic *> byIndex;
        for (const Nic &n : nics_)
            byIndex.insert(n.ifindex, &n);
        QHash<QString, const DefaultRoute *> gwOf; // interface -> its main-table default route
        for (const DefaultRoute &d : routes_) {
            const Nic *n = byIndex.value(d.ifindex);
            if (!n || d.table != kMainTable || n->kind == QLatin1String("tun"))
                continue;
            const DefaultRoute *cur = gwOf.value(n->name);
            const auto better = [](const DefaultRoute &a, const DefaultRoute *b) {
                return !b || (a.family != b->family ? a.family == 4 : a.metric < b->metric);
            };
            if (better(d, cur))
                gwOf.insert(n->name, &d);
            if (d.family == 4 && (!uplinkRoute_ || d.metric < uplinkRoute_->metric)) {
                uplinkRoute_ = &d;
                t_.uplink = n->name;
            }
        }
        if (t_.uplink.isEmpty())
            for (const Nic &n : nics_)
                if ((n.kind == QLatin1String("wifi") || n.kind == QLatin1String("ethernet")) && n.carrier) {
                    t_.uplink = n.name;
                    break;
                }

        TopoNode inet{QStringLiteral("internet"), QStringLiteral("internet"), QStringLiteral("互联网")};
        inet.up = false;
        add(inet);
        QStringList idle;
        double idleRate = -1;
        // Docker makes one bridge per network: they share one node.
        QStringList dockerUsed, dockerIdle;
        double dockerRx = -1, dockerTx = -1;
        for (const Nic &n : nics_) {
            if (!n.master.isEmpty())
                continue; // a bridge port: counted on its bridge
            const bool linkUp = n.up && (n.carrier || n.kind == QLatin1String("loopback"));
            const bool physical = n.kind == QLatin1String("wifi") || n.kind == QLatin1String("ethernet");
            if (n.kind == QLatin1String("bridge") &&
                (n.name.startsWith(QLatin1String("br-")) || n.name == QLatin1String("docker0"))) {
                if (linkUp) {
                    dockerUsed << QStringLiteral("%1 %2 · %3 个端口")
                                      .arg(n.name, n.addrs.isEmpty() ? QString() : n.addrs.first())
                                      .arg(n.ports);
                    dockerRx = sumRate(dockerRx, n.rxBps);
                    dockerTx = sumRate(dockerTx, n.txBps);
                } else {
                    dockerIdle << n.name;
                }
                continue;
            }
            if (n.kind == QLatin1String("bridge") && !linkUp) {
                idle << n.name;
                idleRate = sumRate(idleRate, sumRate(n.rxBps, n.txBps));
                continue;
            }
            if (!physical && n.kind == QLatin1String("virtual") && !(linkUp && n.rxBytes + n.txBytes))
                continue;
            TopoNode v{ifId(n.name),
                       physical                               ? QStringLiteral("nic")
                       : n.kind == QLatin1String("wireguard") ? QStringLiteral("vpn")
                                                              : n.kind,
                       n.name};
            v.up = linkUp;
            v.rxBps = n.rxBps;
            v.txBps = n.txBps;
            v.sub = !n.addrs.isEmpty()               ? n.addrs.first()
                    : !n.up                          ? QStringLiteral("未启用")
                    : !linkUp                        ? QStringLiteral("无载波")
                    : n.kind == QLatin1String("tun") ? QStringLiteral("TUN")
                                                     : n.operstate;
            if (n.kind == QLatin1String("bridge"))
                v.sub += QStringLiteral(" · %1 个端口").arg(n.ports);
            const QString kindText = n.kind == QLatin1String("wifi")        ? QStringLiteral("无线网卡")
                                     : n.kind == QLatin1String("ethernet")  ? QStringLiteral("有线网卡")
                                     : n.kind == QLatin1String("tun")       ? QStringLiteral("TUN 虚拟网卡")
                                     : n.kind == QLatin1String("bridge")    ? QStringLiteral("网桥")
                                     : n.kind == QLatin1String("loopback")  ? QStringLiteral("本机回环")
                                     : n.kind == QLatin1String("wireguard") ? QStringLiteral("WireGuard")
                                                                            : QStringLiteral("虚拟网卡");
            v.detail << kindText + QStringLiteral(" · 状态 ") +
                            (n.operstate.isEmpty() ? QStringLiteral("?") : n.operstate)
                     << (n.up ? (linkUp ? QStringLiteral("已连接") : QStringLiteral("已启用, 无载波"))
                              : QStringLiteral("未启用"));
            for (const QString &a : n.addrs)
                v.detail << QStringLiteral("地址 ") + a;
            if (const DefaultRoute *d = gwOf.value(n.name))
                v.detail << QStringLiteral("默认路由 via %1 metric %2").arg(d->gateway).arg(d->metric);
            add(v);
            if (n.kind == QLatin1String("tun") && owner_ && owner_->tunDevice == n.name)
                node(v.id).sub = QStringLiteral("%1 的 TUN").arg(owner_->name);

            if (physical) {
                const DefaultRoute *d = gwOf.value(n.name);
                if (d && !d->gateway.isEmpty()) {
                    const QString gid = QStringLiteral("gw:") + d->gateway;
                    if (!has(gid)) {
                        TopoNode g{gid, QStringLiteral("gateway"), QStringLiteral("网关")};
                        g.sub = d->gateway;
                        g.up = false;
                        add(g);
                    }
                    TopoNode &g = node(gid);
                    g.up = g.up || linkUp;
                    g.detail << QStringLiteral("经 %1 (metric %2)").arg(n.name).arg(d->metric);
                    edge(v.id, gid, QStringLiteral("uplink"), linkUp ? sumRate(n.rxBps, n.txBps) : -1, 0, linkUp, false,
                         linkUp ? QString() : QStringLiteral("无载波"));
                    if (linkUp)
                        node(QStringLiteral("internet")).up = true;
                    edge(gid, QStringLiteral("internet"), QStringLiteral("internet"),
                         linkUp ? sumRate(n.rxBps, n.txBps) : -1, 0, linkUp);
                } else if (!linkUp) {
                    edge(v.id, QStringLiteral("internet"), QStringLiteral("uplink"), -1, 0, false, false,
                         n.up ? QStringLiteral("无载波") : QStringLiteral("未启用"));
                }
            }
        }
        // A recorded snapshot carries its TUN devices but no interface list.
        for (const TunDevice &d : s_.tuns)
            if (nics_.isEmpty() && !has(ifId(d.name))) {
                TopoNode v{ifId(d.name), QStringLiteral("tun"), d.name};
                v.up = d.up;
                v.sub = owner_ && owner_->tunDevice == d.name ? QStringLiteral("%1 的 TUN").arg(owner_->name)
                                                              : QStringLiteral("TUN");
                add(v);
            }
        if (!dockerUsed.isEmpty() || !dockerIdle.isEmpty()) {
            TopoNode v{ifId(QStringLiteral("docker")), QStringLiteral("bridge"), QStringLiteral("Docker 网桥")};
            v.up = !dockerUsed.isEmpty();
            v.sub = QStringLiteral("%1 个在用 · %2 个空闲").arg(dockerUsed.size()).arg(dockerIdle.size());
            v.rxBps = dockerRx;
            v.txBps = dockerTx;
            v.detail << dockerUsed.mid(0, 8);
            if (!dockerIdle.isEmpty())
                v.detail << QStringLiteral("无容器: ") + dockerIdle.mid(0, 6).join(QStringLiteral(", ")) +
                                (dockerIdle.size() > 6 ? QStringLiteral(" …") : QString());
            add(v);
        }
        if (!idle.isEmpty()) {
            TopoNode v{ifId(QStringLiteral("idle-bridges")), QStringLiteral("bridge"),
                       QStringLiteral("空闲网桥 ×%1").arg(idle.size())};
            v.up = false;
            v.sub = QStringLiteral("无端口连接");
            v.detail << idle.mid(0, 8).join(QStringLiteral(", ")) +
                            (idle.size() > 8 ? QStringLiteral(" …") : QString());
            v.rxBps = idleRate;
            add(v);
        }
        // Forwarded traffic of bridges, VPNs and other virtual links leaves through the uplink.
        const QString up = ifId(t_.uplink);
        for (const TopoNode &n : std::as_const(t_.nodes))
            if (n.kind == QLatin1String("bridge") || n.kind == QLatin1String("vpn") ||
                n.kind == QLatin1String("virtual"))
                edge(n.id, up, QStringLiteral("forward"), n.up ? sumRate(n.rxBps, n.txBps) : -1, 0, n.up, false,
                     n.up ? QString() : QStringLiteral("无载波"));
    }

    // The interface a direct connection to `ip` leaves through.
    QString ifFor(const QString &ip) const {
        const QHostAddress a(ip);
        if (a.isLoopback() && has(ifId(QStringLiteral("lo"))))
            return ifId(QStringLiteral("lo"));
        for (const Nic &n : nics_)
            for (const QString &cidr : n.addrs) {
                const QPair<QHostAddress, int> net = QHostAddress::parseSubnet(cidr);
                if (a.isInSubnet(net) && has(ifId(n.name)))
                    return ifId(n.name);
            }
        return ifId(t_.uplink);
    }

    void proxies() {
        QHash<int, QList<quint16>> listening;
        for (const Socket &so : s_.sockets)
            if (so.proto == Proto::Tcp && so.state == kTcpListen && proxyByPid_.contains(so.pid) &&
                !listening[so.pid].contains(so.localPort))
                listening[so.pid].push_back(so.localPort);
        for (const ProxySummary &ps : r_.proxies) {
            const MihomoInstance *m = proxyByPid_.value(ps.pid);
            TopoNode v{QStringLiteral("proxy:%1").arg(ps.pid), QStringLiteral("proxy"), ps.name};
            v.sub = QStringLiteral("pid %1").arg(ps.pid) +
                    (ps.mode.isEmpty() ? QString() : QStringLiteral(" · ") + ps.mode);
            QList<quint16> ports = m ? m->listenPorts : QList<quint16>{};
            for (quint16 p : listening.value(ps.pid))
                if (!ports.contains(p))
                    ports.push_back(p);
            std::sort(ports.begin(), ports.end());
            v.ports = ports.mid(0, lim_.ports);
            v.rateBps = ps.rateBps;
            v.conns = ps.conns;
            v.warn = !ps.capturedBy.isEmpty() || loopPids_.contains(ps.pid);
            v.detail << (ps.controller.isEmpty() ? QStringLiteral("没有控制接口")
                                                 : QStringLiteral("控制接口 ") + ps.controller +
                                                       (ps.apiReadable ? QString() : QStringLiteral(" (读不到)")));
            if (!ps.tun.isEmpty())
                v.detail << QStringLiteral("TUN %1, 接管本机出站").arg(ps.tun);
            if (!ps.capturedBy.isEmpty())
                v.detail << QStringLiteral("出站被 TUN %1 再次代理 (代理套代理)").arg(ps.capturedBy);
            if (ps.ruleCount)
                v.detail << QStringLiteral("%1 条规则").arg(ps.ruleCount);
            add(v);
        }
        if (owner_ && has(ifId(owner_->tunDevice))) {
            const TopoNode &tun = node(ifId(owner_->tunDevice));
            const QString oid = QStringLiteral("proxy:%1").arg(owner_->pid);
            edge(tun.id, oid, QStringLiteral("tun"), tun.up ? sumRate(tun.rxBps, tun.txBps) : -1, 0, tun.up);
        }
    }

    QString programKey(int pid) const {
        if (proxyByPid_.contains(pid))
            return QStringLiteral("proxy:%1").arg(pid);
        auto it = s_.procs.constFind(pid);
        if (it == s_.procs.cend())
            return {};
        return QStringLiteral("prog:") + (!it->exe.isEmpty() ? it->exe : it->comm);
    }

    void programs() {
        QList<const ProcGroup *> named;
        for (const ProcGroup &g : r_.groups)
            if (!g.key.startsWith(QLatin1String("uid:")) && !g.key.startsWith(QLatin1String("proxy:")))
                named.push_back(&g);
        // Local services other programs connect to stay visible whatever their size.
        QSet<QString> services;
        for (const ProcGroup &g : r_.groups)
            for (const Chain &c : g.chains)
                if (c.hops.size() > 1 && c.hops[1].kind == QLatin1String("local") && c.hops[1].pid)
                    services.insert(programKey(c.hops[1].pid));
        std::stable_sort(named.begin(), named.end(), [&](const ProcGroup *a, const ProcGroup *b) {
            const bool sa = services.contains(QStringLiteral("prog:") + a->key),
                       sb = services.contains(QStringLiteral("prog:") + b->key);
            if (sa != sb)
                return sa;
            return a->conns != b->conns ? a->conns > b->conns : a->name < b->name;
        });
        t_.programsTotal = int(named.size());
        QHash<QString, QString> nodeOfGroup;
        int folded = 0;
        for (const ProcGroup *g : std::as_const(named)) {
            const QString id = QStringLiteral("prog:") + g->key;
            if (t_.programsShown >= lim_.programs && named.size() > lim_.programs + 1) {
                if (!has(QStringLiteral("others")))
                    add({QStringLiteral("others"), QStringLiteral("others"), QString()});
                TopoNode &o = node(QStringLiteral("others"));
                o.conns += g->conns;
                o.rateBps = sumRate(o.rateBps, g->rateBps);
                if (o.detail.size() < 10)
                    o.detail << QStringLiteral("%1 · %2 连接").arg(g->name).arg(g->conns);
                folded++;
                nodeOfGroup.insert(g->key, QStringLiteral("others"));
                continue;
            }
            TopoNode v{id, QStringLiteral("process"), g->name};
            QStringList pids;
            for (int p : g->pids.mid(0, 3))
                pids << QString::number(p);
            v.sub = QStringLiteral("pid ") + pids.join(QStringLiteral(", ")) +
                    (g->pids.size() > 3 ? QStringLiteral(" …") : QString());
            v.rateBps = g->rateBps;
            v.conns = g->conns;
            v.detail << (g->exe.isEmpty() ? g->name : g->exe)
                     << QStringLiteral("TCP %1 · UDP %2").arg(g->tcp).arg(g->udp);
            if (g->avgRttMs >= 0)
                v.detail << QStringLiteral("平均 RTT %1 ms").arg(g->avgRttMs, 0, 'f', 0);
            if (g->retrans)
                v.detail << QStringLiteral("重传 %1").arg(g->retrans);
            add(v);
            t_.programsShown++;
            nodeOfGroup.insert(g->key, id);
        }
        if (folded) {
            TopoNode &o = node(QStringLiteral("others"));
            o.label = QStringLiteral("其他 %1 个程序").arg(folded);
            o.sub = QStringLiteral("%1 连接").arg(o.conns);
        }
        for (const ProcGroup &g : r_.groups) {
            const QString src = g.key.startsWith(QLatin1String("proxy:")) ? g.key : nodeOfGroup.value(g.key);
            if (src.isEmpty())
                continue;
            for (const Chain &c : g.chains)
                chainEdge(src, c);
        }
    }

    void chainEdge(const QString &src, const Chain &c) {
        if (c.hops.size() < 2)
            return;
        const Hop &h = c.hops[1];
        const double bps = c.rateBps;
        const bool fromProxy = src.startsWith(QLatin1String("proxy:"));
        if (h.kind == QLatin1String("proxy")) {
            edge(src, QStringLiteral("proxy:%1").arg(h.pid), QStringLiteral("proxy"), bps, c.conns);
        } else if (h.kind == QLatin1String("local")) {
            // Seen from the interfaces, a connection to a local service runs through lo.
            const QString svc = h.pid ? programKey(h.pid) : QString();
            if (has(svc) && svc.startsWith(QLatin1String("proxy:")))
                edge(src, svc, QStringLiteral("proxy"), bps, c.conns);
            else
                edge(src, ifId(QStringLiteral("lo")), QStringLiteral("local"), bps, c.conns);
            localServices_[h.label] += c.conns;
        } else if (h.kind == QLatin1String("tun")) {
            const QString tun = ifId(h.label.section(u' ', 1));
            // A proxy core whose outbound the TUN takes again: proxy over proxy (or the owner looping back).
            edge(src, tun, QStringLiteral("capture"), bps, c.conns, true, fromProxy);
            if (fromProxy) {
                node(src).warn = true;
                node(tun).warn = has(tun);
            }
        } else if (h.kind == QLatin1String("node") && fromProxy) {
            const MihomoInstance *m = proxyByPid_.value(src.section(u':', 1).toInt());
            const QString out = m && !m->interfaceName.isEmpty() && has(ifId(m->interfaceName)) ? ifId(m->interfaceName)
                                                                                                : ifId(t_.uplink);
            edge(src, out, QStringLiteral("egress"), bps, c.conns);
            egressDone_.insert(src);
        } else if (h.kind == QLatin1String("direct")) {
            const QString out = ifFor(ipOfTarget(c.hops.last().label));
            edge(src, out, fromProxy ? QStringLiteral("egress") : QStringLiteral("direct"), bps, c.conns);
            if (fromProxy)
                egressDone_.insert(src);
        }
    }

    void finish() {
        // Cores whose own sockets are not readable (run as root): their outbound still leaves somewhere.
        for (const ProxySummary &ps : r_.proxies) {
            const QString id = QStringLiteral("proxy:%1").arg(ps.pid);
            if (egressDone_.contains(id))
                continue;
            const MihomoInstance *m = proxyByPid_.value(ps.pid);
            if (!ps.capturedBy.isEmpty()) {
                const QString tun = ifId(ps.capturedBy);
                bool drawn = false;
                for (const TopoEdge &e : std::as_const(t_.edges))
                    drawn = drawn || (e.from == id && e.to == tun);
                if (!drawn)
                    edge(id, tun, QStringLiteral("capture"), ps.rateBps, 0, true, true);
                node(id).warn = true;
                if (has(tun))
                    node(tun).warn = true;
                continue;
            }
            const QString out = m && !m->interfaceName.isEmpty() && has(ifId(m->interfaceName)) ? ifId(m->interfaceName)
                                                                                                : ifId(t_.uplink);
            edge(id, out, QStringLiteral("egress"), ps.rateBps, ps.conns, has(out) ? node(out).up : false);
        }
        // The TUN owner receiving its own outbound back: a loop.
        if (owner_ && loopPids_.contains(owner_->pid) && has(ifId(owner_->tunDevice))) {
            edge(QStringLiteral("proxy:%1").arg(owner_->pid), ifId(owner_->tunDevice), QStringLiteral("capture"), -1, 0,
                 true, true);
            node(ifId(owner_->tunDevice)).warn = true;
        }
        if (has(ifId(QStringLiteral("lo"))) && !localServices_.isEmpty()) {
            QList<QPair<int, QString>> top;
            for (auto it = localServices_.cbegin(); it != localServices_.cend(); ++it)
                top.push_back({-it.value(), it.key()});
            std::sort(top.begin(), top.end());
            TopoNode &lo = node(ifId(QStringLiteral("lo")));
            lo.detail << QStringLiteral("本机服务 (被连接数):");
            for (const auto &x : top.mid(0, 8))
                lo.detail << QStringLiteral("  %1 · %2").arg(x.second).arg(-x.first);
        }
        // A core whose API counters lag its sockets: show at least what leaves it.
        for (TopoNode &n : t_.nodes) {
            if (n.kind != QLatin1String("proxy"))
                continue;
            double out = -1;
            for (const TopoEdge &e : std::as_const(t_.edges))
                if (e.from == n.id)
                    out = sumRate(out, e.bps);
            if (out > n.rateBps)
                n.rateBps = out;
        }
        // A wire into an interface whose link is down cannot carry anything.
        for (TopoEdge &e : t_.edges)
            if (isNetKind(node(e.to).kind) && !node(e.to).up && e.kind != QLatin1String("forward")) {
                e.up = false;
                if (e.state.isEmpty())
                    e.state = node(e.to).sub;
            }
    }

    const Snapshot &s_;
    const Report &r_;
    const QList<Nic> &nics_;
    const QList<DefaultRoute> &routes_;
    const TopoLimits lim_;
    Topology t_;
    QHash<QString, int> index_;
    QHash<QString, int> edgeIndex_;
    QHash<int, const MihomoInstance *> proxyByPid_;
    const MihomoInstance *owner_ = nullptr;
    const DefaultRoute *uplinkRoute_ = nullptr;
    QSet<int> loopPids_;
    QSet<QString> egressDone_;
    QHash<QString, int> localServices_; // "name :port" -> connections from programs
};

} // namespace

Topology buildTopology(const Snapshot &s, const Report &r, const QList<Nic> &nics, const QList<DefaultRoute> &routes,
                       const TopoLimits &lim) {
    return Builder(s, r, nics, routes, lim).run();
}

} // namespace hx::netchain
