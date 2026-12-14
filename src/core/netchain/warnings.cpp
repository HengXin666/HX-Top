#include "analyze.h"

#include <QSet>

#include <algorithm>

namespace hx::netchain {
namespace {

QString kb(double bps) {
    if (bps < 0)
        return QStringLiteral("?");
    if (bps >= 1024 * 1024)
        return QString::number(bps / 1024 / 1024, 'f', 1) + QStringLiteral(" MB/s");
    return QString::number(bps / 1024, 'f', bps < 10 * 1024 ? 1 : 0) + QStringLiteral(" KB/s");
}

} // namespace

// Report post-processing: traffic warnings and the --pid filter.

// Storms, retransmits, CLOSE_WAIT piles, resets, idle-burning cores and the rule line; then sorts all
// warnings most serious first. Split from analyze.cpp to keep each file small.
void addTrafficWarnings(Report &rep, const Snapshot &s, const Thresholds &t, const MihomoInstance *owner) {
    for (const ProcGroup &g : std::as_const(rep.groups)) {
        // Proxy cores and sockets whose owner is unreadable mix many programs' traffic.
        if (g.key.startsWith(QLatin1String("proxy:")) || g.key.startsWith(QLatin1String("uid:")))
            continue;
        int topN = 0;
        QHash<QString, int> perHost;
        for (const Chain &ch : g.chains)
            perHost[ch.hops.last().label] += ch.conns;
        QString topHost;
        for (auto it = perHost.begin(); it != perHost.end(); ++it)
            if (it.value() > topN) {
                topN = it.value();
                topHost = it.key();
            }
        if (g.conns >= t.stormConns || topN >= t.stormPerHost)
            rep.warnings.push_back(
                {QStringLiteral("storm"), QStringLiteral("high"),
                 QStringLiteral("连接风暴: %1 开着 %2 条连接").arg(g.name).arg(g.conns),
                 QStringLiteral(
                     "其中 %1 条都连向 %2. 正常程序对同一站点只需几条长连接; 这么多并发会让代理核心不停建连/握手, "
                     "节点和站点都可能按限流直接重置连接, 也会把代理的 CPU 拉满.")
                     .arg(topN)
                     .arg(topHost),
                 g.pids});
        const double share = g.conns ? double(g.socketsWithRetrans) / g.conns : 0;
        if (g.retrans >= t.retransPerGroup || (g.conns >= t.retransMinSockets && share >= t.retransSocketShare))
            rep.warnings.push_back(
                {QStringLiteral("retrans"), QStringLiteral("medium"), QStringLiteral("重传偏多: %1").arg(g.name),
                 QStringLiteral(
                     "%1 条连接里有 %2 条发生过重传, 共 %3 次, 平均 RTT %4 ms. 丢包会让页面卡住, 严重时连接被重置.")
                     .arg(g.conns)
                     .arg(g.socketsWithRetrans)
                     .arg(g.retrans)
                     .arg(g.avgRttMs < 0 ? QStringLiteral("?") : QString::number(g.avgRttMs, 'f', 0)),
                 g.pids});
        if (g.closeWait >= t.closeWait)
            rep.warnings.push_back(
                {QStringLiteral("resets"), QStringLiteral("medium"),
                 QStringLiteral("%1 有 %2 条连接对方已关闭").arg(g.name).arg(g.closeWait),
                 QStringLiteral("这些连接处于 CLOSE_WAIT: 对端 (站点或代理) 已经断开, 但程序还没关闭它们, "
                                "通常意味着连接被对方重置或超时后程序没有及时处理."),
                 g.pids});
    }
    QList<HostRow> lossy;
    for (const HostRow &h : std::as_const(rep.hosts))
        if (h.retrans >= t.retransPerGroup)
            lossy.push_back(h);
    std::sort(lossy.begin(), lossy.end(), [](const HostRow &a, const HostRow &b) { return a.retrans > b.retrans; });
    for (const HostRow &h : lossy.mid(0, 3)) {
        rep.warnings.push_back({QStringLiteral("retrans"),
                                QStringLiteral("medium"),
                                QStringLiteral("到 %1 重传 %2 次").arg(h.host).arg(h.retrans),
                                QStringLiteral("%1 条连接经 %2, 平均 RTT %3 ms. 这条路径在丢包.")
                                    .arg(h.conns)
                                    .arg(h.via, h.rttMs < 0 ? QStringLiteral("?") : QString::number(h.rttMs, 'f', 0)),
                                {}});
    }
    if (s.intervalS > 0) {
        const double rps = double(s.snmp.estabResets + s.snmp.outRsts) / s.intervalS;
        if (rps >= t.resetsPerSec)
            rep.warnings.push_back({QStringLiteral("resets"),
                                    QStringLiteral("medium"),
                                    QStringLiteral("全机每秒 %1 次 TCP 重置").arg(rps, 0, 'f', 1),
                                    QStringLiteral("本次 %1 s 内: 已建立连接被重置 %2 次, 本机发出 RST %3 次, 建连失败 "
                                                   "%4 次, 重传 %5 段. 网站 \"连接被重置\" 就是这里的计数.")
                                        .arg(s.intervalS, 0, 'f', 1)
                                        .arg(s.snmp.estabResets)
                                        .arg(s.snmp.outRsts)
                                        .arg(s.snmp.attemptFails)
                                        .arg(s.snmp.retransSegs),
                                    {}});
    }
    for (const ProxySummary &ps : std::as_const(rep.proxies)) {
        if (ps.cpuPct >= t.burnCpuPct && ps.rateBps >= 0 && ps.rateBps < t.burnMaxBps)
            rep.warnings.push_back(
                {QStringLiteral("cpu_burn"),
                 QStringLiteral("high"),
                 QStringLiteral("%1 空转: CPU %2%, 流量只有 %3")
                     .arg(ps.name)
                     .arg(ps.cpuPct, 0, 'f', 0)
                     .arg(kb(ps.rateBps)),
                 QStringLiteral("代理核心在几乎没有流量时占满 %1 个核, 同时管理 %2 条连接. 多半是大量短连接/重连 "
                                "(连接风暴) 或代理套代理在反复握手, 而不是在传数据.")
                     .arg(ps.cpuPct / 100.0, 0, 'f', 1)
                     .arg(ps.conns),
                 {ps.pid}});
    }
    if (rep.mihomoDirectRule >= 0)
        rep.warnings.push_back({QStringLiteral("rule"),
                                QStringLiteral("info"),
                                rep.mihomoDirectRule ? QStringLiteral("运行中的规则包含 PROCESS-NAME,mihomo,DIRECT")
                                                     : QStringLiteral("运行中的规则不含 PROCESS-NAME,mihomo,DIRECT"),
                                QStringLiteral("%1 当前加载 %2 条规则.").arg(owner->name).arg(owner->ruleCount),
                                {owner->pid}});
    std::stable_sort(rep.warnings.begin(), rep.warnings.end(), [](const Warning &a, const Warning &b) {
        auto rank = [](const QString &s) {
            return s == QLatin1String("high") ? 0 : s == QLatin1String("medium") ? 1 : 2;
        };
        return rank(a.severity) < rank(b.severity);
    });
}

Report filterPid(const Report &r, int pid) {
    Report out = r;
    out.groups.clear();
    out.hosts.clear();
    out.warnings.clear();
    QSet<QString> names;
    for (const ProcGroup &g : r.groups)
        if (g.pids.contains(pid)) {
            out.groups.push_back(g);
            names.insert(g.name);
        }
    for (const HostRow &h : r.hosts)
        for (const QString &n : h.procs)
            if (names.contains(n)) {
                out.hosts.push_back(h);
                break;
            }
    for (const Warning &w : r.warnings)
        if (w.pids.contains(pid) || std::any_of(out.groups.begin(), out.groups.end(), [&](const ProcGroup &g) {
                return std::any_of(g.pids.begin(), g.pids.end(), [&](int p) { return w.pids.contains(p); });
            }))
            out.warnings.push_back(w);
    return out;
}

} // namespace hx::netchain
