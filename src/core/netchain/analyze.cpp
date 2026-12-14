#include "analyze.h"

#include <QHostAddress>
#include <QMap>
#include <QSet>

#include <algorithm>

namespace hx::netchain {
namespace {

constexpr int kTcpSynSent = 2;
constexpr int kTcpTimeWait = 6;
constexpr int kTcpCloseWait = 8;
constexpr int kTcpListen = 10;

bool isLoopback(const QString &ip) {
    return ip.startsWith(QLatin1String("127.")) || ip == QLatin1String("::1");
}

bool isPrivate(const QString &ip) {
    QHostAddress a(ip);
    if (a.isNull())
        return false;
    return a.isPrivateUse() || a.isLinkLocal() || a.isLoopback();
}

// Addresses a mihomo TUN hands out (fake-ip pool, TUN gateway): always routed into the TUN.
bool isTunPool(const QString &ip) {
    return ip.startsWith(QLatin1String("198.18.")) || ip.startsWith(QLatin1String("198.19.")) ||
           ip.startsWith(QLatin1String("fdfe:dcba:9876:"));
}

QString chainText(const QStringList &chains) {
    QStringList r = chains;
    std::reverse(r.begin(), r.end());
    return r.join(QStringLiteral(" > "));
}

bool isDirect(const QStringList &chains) {
    return chains.isEmpty() || (chains.size() == 1 && (chains.first() == QLatin1String("DIRECT") ||
                                                       chains.first() == QLatin1String("REJECT")));
}

struct Ctx {
    const Snapshot &s;
    QHash<int, const MihomoInstance *> proxyByPid;
    QHash<quint16, int> listenerPid; // loopback/any listener port -> pid
    QHash<quint16, const MihomoInstance *> proxyByPort;
    const MihomoInstance *owner = nullptr; // TUN owner
    const TunDevice *tun = nullptr;
    bool tunCaptures = false;
    QHash<quint32, const MihomoConn *> ownerByTun;            // (srcPort<<16 | dstPort)
    QHash<int, QHash<quint16, const MihomoConn *>> bySrcPort; // proxy pid -> srcPort -> conn
    QHash<int, QString> capturedChain;                        // proxy pid -> most common owner chain for its outbound
    QHash<int, int> capturedCount;                            // proxy pid -> owner conns via TUN that are not DIRECT
    QHash<int, int> capturedDirect;

    explicit Ctx(const Snapshot &snap) : s(snap) {}

    QString procName(int pid) const {
        if (auto *m = proxyByPid.value(pid))
            return m->name;
        auto it = s.procs.constFind(pid);
        if (it == s.procs.cend())
            return pid ? QStringLiteral("pid %1").arg(pid) : QStringLiteral("?");
        return it->comm.isEmpty() ? QStringLiteral("pid %1").arg(pid) : it->comm;
    }

    bool exempt(int pid) const {
        if (pid == (owner ? owner->pid : -1))
            return true;
        auto *m = proxyByPid.value(pid);
        if (!m || !tun)
            return false;
        if (!m->interfaceName.isEmpty())
            return true;
        return m->routingMark && tun->exemptMarks.contains(m->routingMark);
    }

    bool matchesProc(const MihomoConn &c, int pid) const {
        auto it = s.procs.constFind(pid);
        if (it == s.procs.cend())
            return false;
        if (!c.processPath.isEmpty() && !it->exe.isEmpty())
            return c.processPath == it->exe;
        return !c.process.isEmpty() && c.process == it->comm;
    }
};

void addNodes(QList<Hop> &hops, const QStringList &chains, const QString &detail = {}) {
    if (isDirect(chains)) {
        hops.push_back({QStringLiteral("direct"), QStringLiteral("DIRECT"), detail});
        return;
    }
    hops.push_back({QStringLiteral("node"), chainText(chains), detail});
}

struct Resolved {
    QList<Hop> hops;
    QString rule;
    QString target; // host label for the per-host list
    QString via;
    quint64 bytes = 0;
};

Resolved resolve(const Ctx &c, const Socket &so) {
    Resolved r;
    const int pid = so.pid;
    r.hops.push_back(
        {QStringLiteral("process"), c.procName(pid), pid ? QStringLiteral("pid %1").arg(pid) : QString(), pid});
    const QString remote = QStringLiteral("%1:%2").arg(so.remoteIp).arg(so.remotePort);

    if (isLoopback(so.remoteIp)) {
        const MihomoInstance *x = c.proxyByPort.value(so.remotePort);
        if (!x)
            x = c.proxyByPid.value(c.listenerPid.value(so.remotePort));
        if (!x) {
            const int lp = c.listenerPid.value(so.remotePort);
            r.hops.push_back({QStringLiteral("local"),
                              lp ? QStringLiteral("%1 :%2").arg(c.procName(lp)).arg(so.remotePort) : remote, QString(),
                              lp});
            r.target = r.hops.last().label;
            r.via = QStringLiteral("本机");
            return r;
        }
        r.hops.push_back(
            {QStringLiteral("proxy"), x->name, QStringLiteral("pid %1 :%2").arg(x->pid).arg(so.remotePort), x->pid});
        const MihomoConn *k = c.bySrcPort.value(x->pid).value(so.localPort);
        const bool xCaptured = x != c.owner && c.tunCaptures && !c.exempt(x->pid);
        if (xCaptured) {
            r.hops.push_back({QStringLiteral("tun"), QStringLiteral("TUN %1").arg(c.tun->name),
                              c.owner ? c.owner->name : QString(), c.owner ? c.owner->pid : 0});
            const QString oc = c.capturedChain.value(x->pid);
            if (!oc.isEmpty())
                r.hops.push_back({oc == QLatin1String("DIRECT") ? QStringLiteral("direct") : QStringLiteral("node"), oc,
                                  c.owner->name});
        }
        if (k) {
            addNodes(r.hops, k->chains, x->name);
            r.rule = k->rule + (k->rulePayload.isEmpty() ? QString() : u':' + k->rulePayload);
            r.target = k->host.isEmpty() ? k->dstIp + u':' + QString::number(k->dstPort) : k->host;
            r.via = chainText(k->chains);
            r.bytes = k->up + k->down;
        } else {
            r.target = x->apiReadable ? QStringLiteral("?") : QStringLiteral("? (%1 无 API)").arg(x->name);
            r.via = x->name;
        }
        r.hops.push_back({QStringLiteral("target"), r.target, QString()});
        return r;
    }

    if (c.owner && pid == c.owner->pid) {
        r.hops.push_back({QStringLiteral("node"), QStringLiteral("出站"), QStringLiteral("直连网卡")});
        r.target = remote;
        r.via = QStringLiteral("%1 出站").arg(c.owner->name);
        r.hops.push_back({QStringLiteral("target"), remote, QString()});
        return r;
    }

    const bool captured =
        c.tun && (isTunPool(so.remoteIp) || (c.tunCaptures && !c.exempt(pid) && !isPrivate(so.remoteIp)));
    if (captured) {
        r.hops.push_back({QStringLiteral("tun"), QStringLiteral("TUN %1").arg(c.tun->name),
                          c.owner ? c.owner->name : QString(), c.owner ? c.owner->pid : 0});
        const quint32 key = (quint32(so.localPort) << 16) | so.remotePort;
        if (const MihomoConn *k = c.ownerByTun.value(key)) {
            addNodes(r.hops, k->chains, c.owner->name);
            r.rule = k->rule + (k->rulePayload.isEmpty() ? QString() : u':' + k->rulePayload);
            r.target = k->host.isEmpty() ? remote : k->host;
            r.via = chainText(k->chains);
            r.bytes = k->up + k->down;
        } else {
            r.target = remote;
            r.via = QStringLiteral("TUN %1").arg(c.tun->name);
        }
        if (c.proxyByPid.contains(pid))
            r.target = QStringLiteral("%1 (节点)").arg(r.target);
        r.hops.push_back({QStringLiteral("target"), r.target, QString()});
        return r;
    }
    r.hops.push_back({QStringLiteral("direct"), QStringLiteral("直连"),
                      isPrivate(so.remoteIp) ? QStringLiteral("局域网") : QString()});
    r.target = remote;
    r.via = QStringLiteral("直连");
    r.hops.push_back({QStringLiteral("target"), remote, QString()});
    return r;
}

QString hopsKey(const QList<Hop> &hops) {
    QStringList k;
    for (const Hop &h : hops)
        k << h.kind + u'=' + h.label;
    return k.join(u'|');
}

} // namespace

Report analyze(const Snapshot &s, const Thresholds &t) {
    Report rep;
    rep.tsMs = s.tsMs;
    rep.intervalS = s.intervalS;
    rep.tuns = s.tuns;
    Ctx c(s);

    for (const MihomoInstance &m : s.proxies) {
        c.proxyByPid.insert(m.pid, &m);
        for (quint16 p : m.listenPorts)
            c.proxyByPort.insert(p, &m);
    }
    for (const Socket &so : s.sockets)
        if (so.proto == Proto::Tcp && so.state == kTcpListen && so.pid) {
            c.listenerPid.insert(so.localPort, so.pid);
            if (auto *m = c.proxyByPid.value(so.pid))
                c.proxyByPort.insert(so.localPort, m);
        }
    for (const MihomoInstance &m : s.proxies) {
        if (!m.tunEnabled)
            continue;
        for (const TunDevice &d : s.tuns)
            if (d.name == m.tunDevice) {
                c.owner = &m;
                c.tun = &d;
            }
    }
    if (c.tun)
        c.tunCaptures = c.tun->up && (c.tun->capturesLocal || (c.owner && c.owner->tunAutoRoute));
    if (c.owner) {
        for (const MihomoConn &k : c.owner->conns)
            if (k.inbound.contains(QLatin1String("TUN")))
                c.ownerByTun.insert((quint32(k.srcPort) << 16) | k.dstPort, &k);
        for (const MihomoInstance &m : s.proxies) {
            if (&m == c.owner)
                continue;
            QHash<QString, int> chains;
            for (const MihomoConn &k : c.owner->conns) {
                if (!k.inbound.contains(QLatin1String("TUN")) || !c.matchesProc(k, m.pid))
                    continue;
                const QString ch = isDirect(k.chains) ? QStringLiteral("DIRECT") : chainText(k.chains);
                chains[ch]++;
                if (isDirect(k.chains))
                    c.capturedDirect[m.pid]++;
                else
                    c.capturedCount[m.pid]++;
            }
            QString best;
            int bestN = 0;
            for (auto it = chains.begin(); it != chains.end(); ++it)
                if (it.value() > bestN) {
                    best = it.key();
                    bestN = it.value();
                }
            if (!best.isEmpty())
                c.capturedChain.insert(m.pid, best);
        }
    }
    for (const MihomoInstance &m : s.proxies)
        for (const MihomoConn &k : m.conns)
            if (isLoopback(k.srcIp))
                c.bySrcPort[m.pid].insert(k.srcPort, &k);

    // Per program groups. Child processes of one program share a key.
    QMap<QString, ProcGroup> groups;
    QMap<QString, QHash<QString, Chain>> chains;
    QMap<QString, HostRow> hosts;
    QMap<QString, QHash<QString, int>> hostVia;
    QHash<QString, quint64> rttSum;
    QHash<QString, int> rttN;
    QHash<QString, quint64> hostRttSum;
    QHash<QString, int> hostRttN;
    for (const Socket &so : s.sockets) {
        if (so.proto == Proto::Tcp && (so.state == kTcpListen || so.state == kTcpTimeWait))
            continue;
        if (so.remotePort == 0 || !so.inode)
            continue;
        rep.totalSockets++;
        if (!so.pid)
            rep.unresolvedSockets++;
        // A proxy's accepted inbound sockets are the other end of a client's chain.
        if (auto *m = c.proxyByPid.value(so.pid);
            m && isLoopback(so.remoteIp) &&
            (m->listenPorts.contains(so.localPort) || c.listenerPid.value(so.localPort) == so.pid))
            continue;
        auto pit = s.procs.constFind(so.pid);
        const Proc *p = pit != s.procs.cend() ? &*pit : nullptr;
        QString key =
            so.pid ? (p && !p->exe.isEmpty() ? p->exe : c.procName(so.pid)) : QStringLiteral("uid:%1").arg(so.uid);
        if (c.proxyByPid.contains(so.pid))
            key = QStringLiteral("proxy:%1").arg(so.pid);
        ProcGroup &g = groups[key];
        if (g.key.isEmpty()) {
            g.key = key;
            g.name = so.pid ? c.procName(so.pid)
                            : (so.uid == 0 && c.owner && c.owner->apiReadable
                                   ? QStringLiteral("uid 0 (无权读取, 多为 %1 出站)").arg(c.owner->name)
                                   : QStringLiteral("uid %1 (无权读取)").arg(so.uid));
            g.exe = p ? p->exe : QString();
        }
        if (so.pid && !g.pids.contains(so.pid))
            g.pids.push_back(so.pid);
        g.conns++;
        (so.proto == Proto::Tcp ? g.tcp : g.udp)++;
        if (so.proto == Proto::Tcp && so.state == kTcpCloseWait)
            g.closeWait++;
        if (so.proto == Proto::Tcp && so.state == kTcpSynSent)
            g.synSent++;
        g.retrans += so.retrans;
        if (so.retrans)
            g.socketsWithRetrans++;
        if (so.rttUs && !isLoopback(so.remoteIp)) {
            rttSum[key] += so.rttUs;
            rttN[key]++;
        }
        if (s.intervalS > 0)
            g.rateBps += double(so.deltaBytes) / s.intervalS;

        Resolved r = so.pid ? resolve(c, so) : Resolved{};
        if (!so.pid) {
            r.hops = {
                {QStringLiteral("process"), g.name, QString()},
                {QStringLiteral("target"), QStringLiteral("%1:%2").arg(so.remoteIp).arg(so.remotePort), QString()}};
            r.target = r.hops.last().label;
            r.via = QStringLiteral("?");
        }
        Chain &ch = chains[key][hopsKey(r.hops)];
        if (ch.hops.isEmpty()) {
            ch.hops = r.hops;
            ch.rule = r.rule;
        }
        ch.conns++;
        ch.bytes += r.bytes;
        if (s.intervalS > 0)
            ch.rateBps += double(so.deltaBytes) / s.intervalS;

        HostRow &h = hosts[r.target];
        h.host = r.target;
        h.conns++;
        if (!h.procs.contains(g.name))
            h.procs.push_back(g.name);
        h.retrans += so.retrans;
        hostVia[r.target][r.via]++;
        if (so.rttUs && !isLoopback(so.remoteIp)) {
            hostRttSum[r.target] += so.rttUs;
            hostRttN[r.target]++;
        }
    }
    for (auto it = groups.begin(); it != groups.end(); ++it) {
        ProcGroup &g = it.value();
        if (rttN.value(g.key))
            g.avgRttMs = double(rttSum.value(g.key)) / rttN.value(g.key) / 1000.0;
        for (const Chain &ch : std::as_const(chains[g.key]))
            g.chains.push_back(ch);
        std::sort(g.chains.begin(), g.chains.end(), [](const Chain &a, const Chain &b) { return a.conns > b.conns; });
        rep.groups.push_back(g);
    }
    // Unreadable owners mix many programs; list them after the programs we can name.
    std::sort(rep.groups.begin(), rep.groups.end(), [](const ProcGroup &a, const ProcGroup &b) {
        const bool ua = a.key.startsWith(QLatin1String("uid:")), ub = b.key.startsWith(QLatin1String("uid:"));
        return ua != ub ? ub : a.conns > b.conns;
    });
    for (auto it = hosts.begin(); it != hosts.end(); ++it) {
        HostRow h = it.value();
        int best = 0;
        for (auto v = hostVia[h.host].begin(); v != hostVia[h.host].end(); ++v)
            if (v.value() > best) {
                best = v.value();
                h.via = v.key();
            }
        if (hostRttN.value(h.host))
            h.rttMs = double(hostRttSum.value(h.host)) / hostRttN.value(h.host) / 1000.0;
        rep.hosts.push_back(h);
    }
    std::sort(rep.hosts.begin(), rep.hosts.end(), [](const HostRow &a, const HostRow &b) { return a.conns > b.conns; });

    // Proxy cores.
    if (c.owner && c.owner->apiReadable) {
        rep.mihomoDirectRule = 0;
        for (const MihomoRule &r : c.owner->rules)
            if (r.type.startsWith(QLatin1String("ProcessName")) && r.payload == QLatin1String("mihomo") &&
                r.proxy == QLatin1String("DIRECT"))
                rep.mihomoDirectRule = 1;
    }
    for (const MihomoInstance &m : s.proxies) {
        ProxySummary ps;
        ps.pid = m.pid;
        ps.name = m.name;
        ps.controller = m.controller;
        ps.apiReadable = m.apiReadable;
        ps.mode = m.mode;
        ps.tun = m.tunEnabled ? m.tunDevice : QString();
        ps.conns = m.apiReadable ? int(m.conns.size()) : 0;
        ps.cpuPct = s.procs.value(m.pid).cpuPct;
        ps.rateBps = m.rateBps;
        ps.ruleCount = m.ruleCount;
        if (ps.rateBps < 0 && s.intervalS > 0) {
            double sum = 0;
            for (const Socket &so : s.sockets)
                if (so.pid == m.pid)
                    sum += double(so.deltaBytes);
            ps.rateBps = sum / s.intervalS;
        }
        if (&m != c.owner && c.tunCaptures && !c.exempt(m.pid) &&
            (c.capturedCount.value(m.pid) || (!c.owner->apiReadable)))
            ps.capturedBy = c.tun->name;
        rep.proxies.push_back(ps);
    }

    // Warnings, most serious first.
    for (const ProxySummary &ps : std::as_const(rep.proxies)) {
        if (ps.capturedBy.isEmpty())
            continue;
        const int n = c.capturedCount.value(ps.pid);
        const QString oc = c.capturedChain.value(ps.pid);
        QString rule;
        if (rep.mihomoDirectRule == 0)
            rule = QStringLiteral("运行中的 %1 规则里没有 PROCESS-NAME,mihomo,DIRECT (共 %2 条规则), 写进 Merge "
                                  "的那条还没生效: 需要在 Verge 里重新应用订阅/配置.")
                       .arg(c.owner->name)
                       .arg(c.owner->ruleCount);
        else if (rep.mihomoDirectRule == 1)
            rule = QStringLiteral("规则 PROCESS-NAME,mihomo,DIRECT 已在运行中的规则里, 但这些连接仍被代理: 检查 "
                                  "find-process-mode 或进程名是否为 mihomo.");
        rep.warnings.push_back(
            {QStringLiteral("proxy_over_proxy"),
             QStringLiteral("high"),
             QStringLiteral("代理套代理: %1 (pid %2) 的出站又被 %3 的 TUN 接管")
                 .arg(ps.name)
                 .arg(ps.pid)
                 .arg(c.owner->name),
             QStringLiteral("%1 (pid %2) 连接自己的上游节点时, 流量被 TUN 设备 %3 截获, %4 再把它送进 %5. "
                            "结果是同一条连接先过 %4 的节点, 再到 %1 自己的节点, 两层代理: 延迟叠加, "
                            "任一层断开或超时网站就会被重置. 当前有 %6 条这样的连接 (另有 %7 条按规则直连). %8")
                 .arg(ps.name)
                 .arg(ps.pid)
                 .arg(c.tun->name, c.owner->name, oc.isEmpty() ? QStringLiteral("节点") : oc)
                 .arg(n)
                 .arg(c.capturedDirect.value(ps.pid))
                 .arg(rule),
             {ps.pid, c.owner->pid}});
    }
    // Loops: a core that receives its own traffic back through the TUN.
    if (c.owner) {
        int self = 0;
        for (const MihomoConn &k : c.owner->conns)
            if (k.inbound.contains(QLatin1String("TUN")) && c.matchesProc(k, c.owner->pid))
                self++;
        if (self)
            rep.warnings.push_back({QStringLiteral("loop"),
                                    QStringLiteral("high"),
                                    QStringLiteral("回环: %1 自己的出站回到了自己的 TUN").arg(c.owner->name),
                                    QStringLiteral("%1 条连接从 %2 发出后又被 TUN %3 收回, 形成循环, 会耗尽连接并拖垮 "
                                                   "CPU. 通常是 auto-detect-interface 或 routing-mark 失效.")
                                        .arg(self)
                                        .arg(c.owner->name, c.tun->name),
                                    {c.owner->pid}});
    }
    for (const MihomoInstance &m : s.proxies) {
        // A non-owner core whose client traffic comes from another core's listener and goes back: chain revisits a
        // proxy.
        for (const MihomoConn &k : m.conns) {
            QSet<QString> seen;
            for (const QString &h : k.chains)
                if (seen.contains(h)) {
                    rep.warnings.push_back(
                        {QStringLiteral("loop"),
                         QStringLiteral("medium"),
                         QStringLiteral("回环: %1 的代理链重复经过 %2").arg(m.name, h),
                         QStringLiteral("到 %1 的连接链路是 %2, 同一节点出现两次.").arg(k.host, chainText(k.chains)),
                         {m.pid}});
                    goto nextCore;
                } else {
                    seen.insert(h);
                }
        }
    nextCore:;
    }
    addTrafficWarnings(rep, s, t, c.owner);
    return rep;
}

} // namespace hx::netchain
