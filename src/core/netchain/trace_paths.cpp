#include "trace_internal.h"

#include <QMap>

#include <algorithm>

namespace hx::netchain {
namespace detail {
namespace {

struct Next {
    const Link *link = nullptr;
    bool inferred = false;
    QString evidence;
};

// What a relay does with the flows of `in`: the out-links they continue on, a local end, or a break.
struct Continuation {
    QList<Next> next;
    bool localEnd = false;
    QString brokenReason;
    QString brokenDetail;
    QString rule;
};

QString remoteOf(const Socket &so) {
    return endpoint(so.remoteIp, so.remotePort);
}

bool linkHasRemote(const Graph &g, const Link &l, const QSet<QString> &remotes) {
    for (int i : l.sockets)
        if (remotes.contains(remoteOf(g.s.sockets[i])))
            return true;
    return false;
}

bool correlates(const Graph &g, const Link &in, const Link &out) {
    for (int a : in.sockets) {
        const quint64 da = g.s.sockets[a].deltaBytes;
        if (!da)
            continue;
        for (int b : out.sockets) {
            const quint64 db = g.s.sockets[b].deltaBytes;
            const quint64 diff = da > db ? da - db : db - da;
            if (db && diff <= std::max<quint64>(4096, da / 5))
                return true;
        }
    }
    return false;
}

Continuation continueAt(const Graph &g, const QString &node, const Link &in) {
    Continuation c;
    static const QList<Link> none;
    auto found = g.t.out.constFind(node);
    const QList<Link> &links = found != g.t.out.cend() ? *found : none;
    const NodeInfo info = g.t.nodes.value(node);
    const bool api = info.pid && g.ix.apiByPid.contains(info.pid);
    const bool relay = api || in.step.kind == Step::Tun || g.relays.contains(node);
    // An unreadable owner mixes every process of that uid: its own links are no evidence for this flow.
    if (links.isEmpty() || node.startsWith(QLatin1String("uid:"))) {
        if (node.startsWith(QLatin1String("uid:"))) {
            c.brokenReason = QStringLiteral("permission");
            c.brokenDetail = QStringLiteral("%1: 无权读取它的 socket, 不知道它把流量交给谁").arg(info.label);
            return c;
        }
        if (in.step.kind == Step::Tun || api) {
            const bool anySocket = std::any_of(g.s.sockets.begin(), g.s.sockets.end(),
                                               [&](const Socket &so) { return so.pid == info.pid; });
            c.brokenReason = anySocket ? QStringLiteral("no_outbound") : QStringLiteral("permission");
            c.brokenDetail = anySocket ? QStringLiteral("%1 没有出站连接").arg(info.label)
                                       : QStringLiteral("%1 (uid %2) 的 socket 一条都读不到, 不知道它把流量交给谁")
                                             .arg(info.label)
                                             .arg(info.uid);
            return c;
        }
        c.localEnd = true;
        return c;
    }
    // A controller API names each inbound flow's rule and the address it really dialled (remoteDestination).
    QSet<QString> dialled;   // "ip" for a proxy node, "ip|port" for a direct dial
    QSet<QString> direct;    // dst "ip|port" of direct flows the API gave no dialled address for
    QSet<QString> allDirect; // every direct dst of this relay
    QHash<QString, int> rules;
    bool blindProxied = false;
    if (api) {
        for (const ApiConn &k : g.ix.apiByPid.value(info.pid)->conns)
            if (isDirectChain(k.chains))
                allDirect.insert(k.dstIp + u'|' + QString::number(k.dstPort));
        QList<const ApiConn *> flows;
        for (int i : in.sockets)
            if (const ApiConn *k = g.conn.value(i))
                flows << k;
        if (in.from.startsWith(QLatin1String("src:")))
            for (const ApiConn &k : g.ix.apiByPid.value(info.pid)->conns)
                if (k.srcIp == in.from.mid(4))
                    flows << &k;
        for (const ApiConn *k : std::as_const(flows)) {
            const bool isDirect = isDirectChain(k->chains);
            rules[ruleText(*k)]++;
            const QString remote = k->remoteDestination;
            if (!remote.isEmpty())
                dialled.insert(isDirect ? remote + u'|' + QString::number(k->dstPort) : remote);
            else if (isDirect)
                direct.insert(k->dstIp + u'|' + QString::number(k->dstPort));
            else
                blindProxied = true;
        }
    }
    int best = 0;
    for (auto it = rules.cbegin(); it != rules.cend(); ++it)
        if (it.value() > best) {
            best = it.value();
            c.rule = it.key();
        }
    if (!rules.isEmpty()) {
        for (const Link &l : links) {
            bool exact = false, byDst = false, other = !l.sockets.isEmpty() && l.step.kind != Step::Broken;
            for (int i : l.sockets) {
                const Socket &so = g.s.sockets[i];
                const QString ipPort = so.remoteIp + u'|' + QString::number(so.remotePort);
                exact = exact || dialled.contains(so.remoteIp) || dialled.contains(ipPort);
                byDst = byDst || direct.contains(ipPort);
                other = other && !allDirect.contains(ipPort);
            }
            if (exact)
                c.next.push_back({&l, false, QStringLiteral("代理 API: 实际连接的地址就是这条出站 socket 的对端")});
            else if (byDst)
                c.next.push_back({&l, false, QStringLiteral("代理 API: 规则直连, 出站 socket 的目标与之相同")});
            else if (blindProxied && other)
                c.next.push_back(
                    {&l, true, QStringLiteral("代理 API: 经代理节点, 没给出实际连接地址, 按非直连出站推断")});
        }
        if (c.next.isEmpty()) {
            c.brokenReason = QStringLiteral("no_matching_connection");
            c.brokenDetail = QStringLiteral("%1 的代理 API 说这些连接走 %2, 但它看得见的出站里没有对应的 socket")
                                 .arg(info.label, c.rule);
        }
        return c;
    }
    if (!relay)
        for (const Link &l : links)
            if (correlates(g, in, l))
                c.next.push_back({&l, true, QStringLiteral("进出流量吻合 (本次采样字节数相近)")});
    // Fallback: every out-link, except one back into this relay (its own traffic, reported headed by itself).
    if (c.next.isEmpty())
        for (const Link &l : links)
            if (l.step.to != node)
                c.next.push_back(
                    {&l, true,
                     relay ? QStringLiteral("%1 没有可读的代理 API, 无法逐条对应, 列出它的全部出站").arg(info.label)
                           : QStringLiteral("%1 有自己的出站; 没有代理 API, 流量也对不上, 按全部出站推断")
                                 .arg(info.label)});
    // Its only outbound goes back into itself: the flow most likely does too.
    if (c.next.isEmpty())
        for (const Link &l : links)
            c.next.push_back({&l, true, QStringLiteral("%1 看得见的出站只有回到它自己的这一条").arg(info.label)});
    if (api)
        for (Next &n : c.next)
            n.evidence = QStringLiteral("%1 的代理 API 里没有这些连接 (可能刚结束), 无法逐条对应, 列出它的全部出站")
                             .arg(info.label);
    return c;
}

struct Walker {
    Graph &g;
    const TraceLimits &lim;
    QString head;
    const Link *headLink = nullptr;
    QMap<QString, Chain> chains; // by hop signature
    QSet<QString> visited;
    QSet<const Link *> &walked;

    Hop nodeHop(const QString &id, const QString &kind) const {
        const NodeInfo n = g.t.nodes.value(id);
        Hop h;
        h.kind = kind;
        h.label = n.label;
        h.detail = n.detail;
        h.pid = n.pid;
        return h;
    }

    void record(QList<Hop> hops, const QString &status, const QString &reason, int returnsTo, const QString &rule) {
        QStringList sig;
        bool inferred = false;
        for (const Hop &h : hops) {
            sig << h.kind + u'=' + h.label;
            inferred = inferred || h.inferred;
        }
        const QString key = sig.join(u'|');
        Chain &c = chains[key];
        if (c.hops.isEmpty()) {
            c.head = head;
            c.hops = std::move(hops);
            c.status = status;
            c.reason = reason;
            c.returnsTo = returnsTo;
            c.inferred = inferred;
            c.rule = rule;
            c.conns = int(headLink->sockets.size()) + headLink->apiConns;
            c.rateBps = headLink->rateBps;
            c.bytes = headLink->bytes;
            QHash<QString, int> tally;
            for (int i : headLink->sockets)
                tally[g.t.target.value(i)]++;
            QList<QPair<int, QString>> top;
            for (auto it = tally.cbegin(); it != tally.cend(); ++it)
                top.push_back({-it.value(), it.key()});
            std::sort(top.begin(), top.end());
            for (const auto &x : top.mid(0, 3))
                c.targets << x.second;
        }
    }

    void walk(QList<Hop> hops, QStringList path, const Link &l, const QString &evidence, bool inferred, QString rule) {
        visited.insert(l.from);
        walked.insert(&l);
        const Step &st = l.step;
        const bool inf = inferred || st.inferred; // this hop only: the relay's choice or the socket's own step
        const QString ev = evidence.isEmpty() ? st.evidence : evidence + QStringLiteral("; ") + st.evidence;
        if (st.kind == Step::Broken) {
            hops.push_back({QStringLiteral("unknown"), st.via.isEmpty() ? QStringLiteral("?") : st.via, st.detail, 0,
                            st.via, inf, ev});
            record(hops, QStringLiteral("broken"), st.reason + u':' + st.detail, -1, rule);
            return;
        }
        if (st.kind == Step::Egress) {
            hops.push_back({QStringLiteral("iface"), st.iface, QString(), 0, st.via, inf, ev});
            hops.push_back({st.tail,
                            st.tail == QLatin1String("internet") ? QStringLiteral("互联网") : QStringLiteral("局域网"),
                            QString(), 0, QString(), false, QString()});
            record(hops, QStringLiteral("ok"), QString(), -1, rule);
            return;
        }
        if (st.kind == Step::Tun)
            hops.push_back({QStringLiteral("tun"), st.iface, QStringLiteral("TUN 设备"), 0, st.via, inf, ev});
        if (st.to == l.from && st.kind == Step::Peer) {
            Hop h = nodeHop(st.to, QStringLiteral("local"));
            h.label += QStringLiteral(" (自己连自己)");
            h.via = st.via;
            h.evidence = ev;
            hops.push_back(h);
            record(hops, QStringLiteral("ok"), QString(), -1, rule);
            return;
        }
        Hop next = nodeHop(st.to, QStringLiteral("process"));
        next.via = st.kind == Step::Tun ? QString() : st.via;
        next.inferred = inf && st.kind != Step::Tun;
        next.evidence = st.kind == Step::Tun ? QString() : ev;
        const int seen = int(path.indexOf(st.to));
        if (seen >= 0) {
            int at = -1;
            for (int i = 0; i < hops.size() && at < 0; ++i)
                if (hops[i].kind == QLatin1String("process") && hops[i].label == next.label && hops[i].pid == next.pid)
                    at = i;
            hops.push_back(next);
            record(hops, QStringLiteral("loop"), QString(), at, rule);
            return;
        }
        hops.push_back(next);
        path.push_back(st.to);
        if (path.size() > lim.depth) {
            hops.push_back({QStringLiteral("unknown"), QStringLiteral("?"), QString(), 0, QString(), false, QString()});
            record(hops, QStringLiteral("broken"), QStringLiteral("too_deep:超过 %1 跳仍未到达互联网").arg(lim.depth),
                   -1, rule);
            return;
        }
        const Continuation c = continueAt(g, st.to, l);
        if (!c.rule.isEmpty())
            rule = c.rule;
        if (c.localEnd) {
            hops.last().kind = QStringLiteral("local");
            record(hops, QStringLiteral("ok"), QString(), -1, rule);
            return;
        }
        if (!c.brokenReason.isEmpty()) {
            // The break is after the last hop reached: an unknown hop stands for where it would go.
            hops.push_back(
                {QStringLiteral("unknown"), QStringLiteral("?"), c.brokenDetail, 0, QString(), false, QString()});
            record(hops, QStringLiteral("broken"), c.brokenReason + u':' + c.brokenDetail, -1, rule);
            return;
        }
        for (const Next &n : c.next) {
            if (int(chains.size()) >= lim.chainsPerHead) {
                g.t.omitted++;
                continue;
            }
            walk(hops, path, *n.link, n.evidence, n.inferred, rule);
        }
    }

    void run() {
        auto it = g.t.out.constFind(head);
        if (it == g.t.out.cend())
            return;
        for (const Link &l : *it)
            runLink(l);
    }

    void runLink(const Link &l) {
        headLink = &l;
        walk({nodeHop(head, QStringLiteral("process"))}, {head}, l, QString(), false, QString());
    }
};

} // namespace

void buildChains(Graph &g, const TraceLimits &lim) {
    QStringList heads;
    for (auto it = g.t.out.cbegin(); it != g.t.out.cend(); ++it)
        if (!g.t.inbound.value(it.key()))
            heads << it.key();
    std::sort(heads.begin(), heads.end());
    QSet<QString> reached;
    QSet<const Link *> walked;
    auto runHead = [&](const QString &head) {
        Walker w{g, lim, head, nullptr, {}, {}, walked};
        w.run();
        reached.unite(w.visited);
        for (Chain &c : w.chains)
            g.t.chains.push_back(std::move(c));
    };
    for (const QString &h : std::as_const(heads))
        runHead(h);
    // Nodes only reachable from themselves (a cycle with no outside head) still get their chains.
    QStringList rest;
    for (auto it = g.t.out.cbegin(); it != g.t.out.cend(); ++it)
        if (!reached.contains(it.key()))
            rest << it.key();
    std::sort(rest.begin(), rest.end());
    for (const QString &h : std::as_const(rest))
        if (!reached.contains(h))
            runHead(h);
    // A relay's out-links no inbound flow was matched to are its own traffic: chains headed by the relay, so
    // every socket ends up in some chain.
    for (auto it = g.t.out.cbegin(); it != g.t.out.cend(); ++it)
        for (const Link &l : *it)
            if (!walked.contains(&l)) {
                Walker w{g, lim, it.key(), nullptr, {}, {}, walked};
                w.runLink(l);
                for (Chain &c : w.chains)
                    g.t.chains.push_back(std::move(c));
            }
    // The same path reached from different links of one head is one chain.
    QHash<QString, int> seen;
    QList<Chain> merged;
    for (Chain &c : g.t.chains) {
        QStringList sig{c.head};
        for (const Hop &h : c.hops)
            sig << h.kind + u'=' + h.label;
        const QString key = sig.join(u'|');
        auto it = seen.constFind(key);
        if (it == seen.cend()) {
            seen.insert(key, int(merged.size()));
            merged.push_back(std::move(c));
            continue;
        }
        Chain &m = merged[*it];
        m.conns += c.conns;
        m.rateBps += c.rateBps;
        m.bytes += c.bytes;
        m.inferred = m.inferred || c.inferred;
        for (const QString &t : std::as_const(c.targets))
            if (m.targets.size() < 3 && !m.targets.contains(t))
                m.targets << t;
    }
    g.t.chains = std::move(merged);
    std::stable_sort(g.t.chains.begin(), g.t.chains.end(),
                     [](const Chain &a, const Chain &b) { return a.conns > b.conns; });
}

} // namespace detail

Trace traceChains(const Snapshot &s, const TraceLimits &lim) {
    const detail::Index ix(s);
    detail::Graph g{s, ix, {}, {}, {}};
    detail::buildLinks(g);
    detail::buildChains(g, lim);
    return std::move(g.t);
}

} // namespace hx::netchain
