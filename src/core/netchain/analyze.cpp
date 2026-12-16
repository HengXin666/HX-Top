#include "analyze.h"

#include "trace.h"

#include <QHostAddress>
#include <QMap>
#include <QSet>

#include <algorithm>

namespace hx::netchain {
namespace {

constexpr int kTcpSynSent = 2;
constexpr int kTcpCloseWait = 8;

QString hopsText(const QList<Hop> &hops, int from = 0) {
    QStringList t;
    for (int i = from; i < hops.size(); ++i)
        t << hops[i].label;
    return t.join(QStringLiteral(" → "));
}

QString groupKey(const Trace &tr, const Snapshot &s, const QString &node) {
    const NodeInfo n = tr.nodes.value(node);
    if (!n.pid)
        return node;
    const Proc p = s.procs.value(n.pid);
    return p.exe.isEmpty() ? n.label : p.exe;
}

QList<int> chainPids(const Chain &c, int from = 0) {
    QList<int> out;
    for (int i = from; i < c.hops.size(); ++i)
        if (c.hops[i].pid && !out.contains(c.hops[i].pid))
            out << c.hops[i].pid;
    return out;
}

void chainWarnings(Report &rep, const Trace &tr, const Snapshot &s) {
    // A proxy by evidence: it answers a controller API or holds a TUN, whatever its name.
    auto isProxy = [&](int pid) {
        return std::any_of(s.apis.begin(), s.apis.end(),
                           [&](const ProxyApi &m) { return m.pid == pid && m.apiReadable; }) ||
               std::any_of(s.tuns.begin(), s.tuns.end(), [&](const TunDevice &d) { return d.ownerPid == pid; });
    };
    QMap<QString, Warning> loops, breaks;
    QMap<QString, int> loopConns, breakConns;
    for (const Chain &c : tr.chains) {
        if (c.status == QLatin1String("loop")) {
            const Hop &back = c.hops[c.returnsTo];
            const QString cycle = hopsText(c.hops, c.returnsTo);
            Warning &w = loops[cycle];
            loopConns[cycle] += c.conns;
            w.kind = QStringLiteral("loop");
            bool guessed = false; // an inferred hop inside the cycle
            for (int i = c.returnsTo + 1; i < c.hops.size(); ++i)
                guessed = guessed || c.hops[i].inferred;
            w.severity = guessed ? QStringLiteral("medium") : QStringLiteral("high");
            w.title = QStringLiteral("%1回环: 回到了 %2").arg(guessed ? QStringLiteral("疑似") : QString(), back.label);
            const QString before = c.returnsTo > 0 ? hopsText(c.hops.mid(0, c.returnsTo + 1)) : QString();
            w.detail = QStringLiteral("%1 条连接从 %2 出发%3, 又回到了 %4 (pid %5), 永远到不了互联网. 环路: %6.%7")
                           .arg(loopConns[cycle])
                           .arg(c.hops.first().label, before.isEmpty() ? QString() : QStringLiteral(", 经 ") + before,
                                back.label)
                           .arg(back.pid)
                           .arg(cycle, guessed ? QStringLiteral(" 环里有推断的一跳, 见链路详情") : QString());
            w.pids = chainPids(c, c.returnsTo);
        } else if (c.status == QLatin1String("broken")) {
            const int last = int(c.hops.size()) - 2;
            const QString at = last >= 0 ? c.hops[last].label : c.hops.first().label;
            const QString why = c.reason.section(u':', 1);
            const QString key = at + u'|' + why;
            Warning &w = breaks[key];
            breakConns[key] += c.conns;
            w.kind = QStringLiteral("broken");
            w.severity = QStringLiteral("medium");
            w.title = QStringLiteral("链路断开: 走到 %1 为止").arg(at);
            w.detail = QStringLiteral("%1 条连接到 %2 后追不下去: %3").arg(breakConns[key]).arg(at, why);
            w.pids = chainPids(c);
        }
    }
    // A process carrying others' traffic whose own outbound goes into another such process: two relays in a
    // row. Only links seen exactly (peer socket, TUN source) count, whichever inbound flow they carry.
    for (auto it = tr.out.cbegin(); it != tr.out.cend(); ++it) {
        const NodeInfo r = tr.nodes.value(it.key());
        if (!r.pid || !tr.inbound.value(it.key()))
            continue;
        for (const Link &l : *it) {
            const NodeInfo next = tr.nodes.value(l.step.to);
            if (l.step.inferred || !next.pid || next.pid == r.pid || !isProxy(next.pid) ||
                (l.step.kind != Step::Peer && l.step.kind != Step::Tun))
                continue;
            QHash<QString, int> rules;
            for (int i : l.sockets)
                if (tr.ruleOf.contains(i))
                    rules[tr.ruleOf.value(i)]++;
            QString rule;
            int best = 0;
            for (auto k = rules.cbegin(); k != rules.cend(); ++k)
                if (k.value() > best) {
                    best = k.value();
                    rule = k.key();
                }
            // The second relay sending it straight out only adds a hop; through its own nodes it is two proxies.
            // A plain forwarder in front of a proxy is one extra hop, not two proxies.
            const bool passThrough =
                !isProxy(r.pid) || (!rule.isEmpty() && rules.size() == 1 && rule.endsWith(QStringLiteral("→ DIRECT")));
            const bool viaTun = l.step.kind == Step::Tun;
            const QString how =
                viaTun ? QStringLiteral("%1 的出站被 TUN %2 交给 %3").arg(r.label, l.step.iface, next.label)
                       : QStringLiteral("%1 把出站交给 %2 (%3)").arg(r.label, next.label, l.step.via);
            Warning w;
            w.kind = QStringLiteral("proxy_over_proxy");
            w.severity = passThrough ? QStringLiteral("info") : QStringLiteral("high");
            w.title = (passThrough ? QStringLiteral("多绕一层: ") : QStringLiteral("代理套代理: ")) + how;
            w.detail = QStringLiteral("%1 替 %2 条别的连接做中转, 它自己有 %3 条出站又进了 %4. %5%6")
                           .arg(r.label)
                           .arg(tr.inbound.value(it.key()))
                           .arg(l.sockets.size())
                           .arg(next.label,
                                !isProxy(r.pid) ? QStringLiteral("%1 没有代理接口也不持有 TUN, 只是转发.").arg(r.label)
                                : passThrough   ? QStringLiteral("%1 按规则直连放行, 只多一次转发.").arg(next.label)
                                                : QStringLiteral("两层代理, 延迟叠加, 任一层断开网站就会被重置."),
                                rule.isEmpty() ? QString()
                                               : QStringLiteral(" %1 对这些连接命中的规则: %2.").arg(next.label, rule));
            w.pids = {r.pid, next.pid};
            rep.warnings.push_back(w);
        }
    }
    for (const Warning &w : std::as_const(loops))
        rep.warnings.push_back(w);
    for (const Warning &w : std::as_const(breaks))
        rep.warnings.push_back(w);
}

} // namespace

Report analyze(const Snapshot &s, const Thresholds &t) {
    Report rep;
    rep.tsMs = s.tsMs;
    rep.intervalS = s.intervalS;
    rep.tuns = s.tuns;
    const Trace tr = traceChains(s);
    rep.chains = tr.chains;

    QMap<QString, ProcGroup> groups;
    QHash<QString, quint64> rttSum;
    QHash<QString, int> rttN;
    QMap<QString, HostRow> hosts;
    QMap<QString, QHash<QString, int>> hostVia;
    QHash<QString, quint64> hostRttSum;
    QHash<QString, int> hostRttN;
    QHash<QString, QString> keyOfNode;
    for (int i : tr.outbound) {
        const Socket &so = s.sockets[i];
        const QString node = tr.headOf.value(i);
        const QString key = groupKey(tr, s, node);
        // An unreadable socket folded onto a relay has no pid of its own; it belongs to the node's process.
        const int pid = so.pid ? so.pid : tr.nodes.value(node).pid;
        keyOfNode.insert(node, key);
        rep.totalSockets++;
        if (!so.pid)
            rep.unresolvedSockets++;
        ProcGroup &g = groups[key];
        if (g.key.isEmpty()) {
            g.key = key;
            g.name = tr.nodes.value(node).label;
            g.exe = s.procs.value(pid).exe;
        }
        if (pid && !g.pids.contains(pid))
            g.pids.push_back(pid);
        g.conns++;
        (so.proto == Proto::Tcp ? g.tcp : g.udp)++;
        if (so.proto == Proto::Tcp && so.state == kTcpCloseWait)
            g.closeWait++;
        if (so.proto == Proto::Tcp && so.state == kTcpSynSent)
            g.synSent++;
        g.retrans += so.retrans;
        if (so.retrans)
            g.socketsWithRetrans++;
        const bool loop = QHostAddress(so.remoteIp).isLoopback();
        if (so.rttUs && !loop) {
            rttSum[key] += so.rttUs;
            rttN[key]++;
        }
        if (s.intervalS > 0)
            g.rateBps += double(so.deltaBytes) / s.intervalS;
        const QString target = tr.target.value(i);
        HostRow &h = hosts[target];
        h.host = target;
        h.conns++;
        if (!h.procs.contains(g.name))
            h.procs.push_back(g.name);
        h.retrans += so.retrans;
        hostVia[target][tr.nextOf.value(i)]++;
        if (so.rttUs && !loop) {
            hostRttSum[target] += so.rttUs;
            hostRttN[target]++;
        }
    }
    for (const Chain &c : tr.chains) {
        const QString key = keyOfNode.value(c.head, c.head);
        ProcGroup &g = groups[key];
        if (g.key.isEmpty()) { // a source only an API reports: no socket of ours behind it
            g.key = key;
            g.name = c.hops.first().label;
            g.conns = c.conns;
        }
        // Processes of one program share a group; the same path from two of them is one row.
        auto same = std::find_if(g.chains.begin(), g.chains.end(), [&](const Chain &x) {
            if (x.hops.size() != c.hops.size() || x.status != c.status)
                return false;
            for (int i = 0; i < x.hops.size(); ++i)
                if (x.hops[i].kind != c.hops[i].kind || x.hops[i].label != c.hops[i].label)
                    return false;
            return true;
        });
        if (same == g.chains.end()) {
            g.chains.push_back(c);
            continue;
        }
        same->conns += c.conns;
        same->rateBps += c.rateBps;
        same->bytes += c.bytes;
        same->inferred = same->inferred || c.inferred;
    }
    for (auto it = groups.begin(); it != groups.end(); ++it) {
        ProcGroup &g = it.value();
        if (rttN.value(g.key))
            g.avgRttMs = double(rttSum.value(g.key)) / rttN.value(g.key) / 1000.0;
        // Loops and breaks first: they are what the page is for.
        std::sort(g.chains.begin(), g.chains.end(), [](const Chain &a, const Chain &b) {
            auto rank = [](const Chain &c) {
                return c.status == QLatin1String("loop") ? 0 : c.status == QLatin1String("ok") ? 2 : 1;
            };
            return rank(a) != rank(b) ? rank(a) < rank(b) : a.conns > b.conns;
        });
        rep.groups.push_back(g);
    }
    // Owners we cannot read mix many programs; list them after the programs we can name.
    std::sort(rep.groups.begin(), rep.groups.end(), [](const ProcGroup &a, const ProcGroup &b) {
        const bool ua = a.key.startsWith(QLatin1String("uid:")), ub = b.key.startsWith(QLatin1String("uid:"));
        if (ua != ub)
            return ub;
        // Programs that head chains before relays that only carry others' (their stats stay listed).
        if (a.chains.isEmpty() != b.chains.isEmpty())
            return b.chains.isEmpty();
        return a.conns > b.conns;
    });
    for (auto it = hosts.begin(); it != hosts.end(); ++it) {
        HostRow h = it.value();
        int best = 0;
        for (auto v = hostVia[h.host].cbegin(); v != hostVia[h.host].cend(); ++v)
            if (v.value() > best) {
                best = v.value();
                h.via = v.key();
            }
        if (hostRttN.value(h.host))
            h.rttMs = double(hostRttSum.value(h.host)) / hostRttN.value(h.host) / 1000.0;
        rep.hosts.push_back(h);
    }
    std::sort(rep.hosts.begin(), rep.hosts.end(), [](const HostRow &a, const HostRow &b) { return a.conns > b.conns; });

    // Relays: TUN holders, and processes other processes connect to that pass traffic on (they have
    // outbound links of their own) or answer a controller API. A local service that only answers is a tail.
    QHash<int, const ProxyApi *> apis;
    for (const ProxyApi &m : s.apis)
        apis.insert(m.pid, &m);
    QSet<int> relayPids;
    for (auto it = tr.inbound.cbegin(); it != tr.inbound.cend(); ++it) {
        const int pid = tr.nodes.value(it.key()).pid;
        if (pid && (!tr.out.value(it.key()).isEmpty() || apis.contains(pid)))
            relayPids.insert(pid);
    }
    for (const TunDevice &d : s.tuns)
        if (d.ownerPid)
            relayPids.insert(d.ownerPid);
    QList<int> relayList(relayPids.begin(), relayPids.end());
    std::sort(relayList.begin(), relayList.end());
    for (int pid : relayList) {
        const QString node = QStringLiteral("pid:%1").arg(pid);
        ProxySummary ps;
        ps.pid = pid;
        ps.name = tr.nodes.value(node).label;
        ps.inbound = tr.inbound.value(node);
        ps.cpuPct = s.procs.value(pid).cpuPct;
        if (const ProxyApi *m = apis.value(pid)) {
            ps.controller = m->controller;
            ps.apiReadable = m->apiReadable;
            ps.mode = m->mode;
            ps.conns = m->apiReadable ? int(m->conns.size()) : 0;
            ps.rateBps = m->rateBps;
        }
        for (const TunDevice &d : s.tuns)
            if (d.ownerPid == pid)
                ps.tun = d.name;
        double sum = 0;
        for (const Link &l : tr.out.value(node)) {
            sum += l.rateBps;
            if (l.step.kind == Step::Tun && l.step.to != node)
                ps.capturedBy = l.step.iface;
            if (!ps.apiReadable)
                ps.conns += int(l.sockets.size());
        }
        if (ps.rateBps < 0 && s.intervalS > 0)
            ps.rateBps = sum;
        rep.proxies.push_back(ps);
    }
    chainWarnings(rep, tr, s);
    addTrafficWarnings(rep, s, t);
    return rep;
}

} // namespace hx::netchain
