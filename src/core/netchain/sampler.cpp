#include "sampler.h"

#include "netlink.h"
#include "nics.h"
#include "proxyapi.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QSet>

#include <algorithm>

namespace hx::netchain {

SnmpDelta readTcpSnmp(const QString &path) {
    SnmpDelta d;
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return d;
    QList<QByteArray> head;
    for (const QByteArray &line : f.readAll().split('\n')) {
        if (!line.startsWith("Tcp:"))
            continue;
        const QList<QByteArray> cols = line.simplified().split(' ');
        if (head.isEmpty()) {
            head = cols;
            continue;
        }
        for (int i = 1; i < cols.size() && i < head.size(); ++i) {
            const quint64 v = cols[i].toULongLong();
            if (head[i] == "EstabResets")
                d.estabResets = v;
            else if (head[i] == "OutRsts")
                d.outRsts = v;
            else if (head[i] == "RetransSegs")
                d.retransSegs = v;
            else if (head[i] == "AttemptFails")
                d.attemptFails = v;
        }
        break;
    }
    return d;
}

Sampler::Sampler() {
    clock_.start();
}

void Sampler::readRouting(Snapshot &s) {
    QString err;
    dumpRouteRules(s.rules, &err);
    s.routes = dumpRoutes();
    QHash<int, QList<IfAddr>> addrs;
    dumpAddrs(addrs);
    const QDir net(QStringLiteral("/sys/class/net"));
    for (const QString &name : net.entryList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::System)) {
        const QDir dev(net.filePath(name));
        Iface f;
        f.name = name;
        f.kind = ifaceKind(dev, name);
        QFile idx(dev.filePath(QStringLiteral("ifindex")));
        if (idx.open(QIODevice::ReadOnly))
            f.index = idx.readAll().trimmed().toInt();
        QFile flags(dev.filePath(QStringLiteral("flags")));
        if (flags.open(QIODevice::ReadOnly))
            f.up = flags.readAll().trimmed().toUInt(nullptr, 16) & 0x1;
        f.addrs = addrs.value(f.index);
        s.ifaces.push_back(f);
        if (f.kind != QLatin1String("tun"))
            continue;
        TunDevice d;
        d.name = f.name;
        d.ifindex = f.index;
        d.up = f.up;
        d.routeTables = defaultRouteTablesVia(d.ifindex, s.routes);
        s.tuns.push_back(d);
    }
}

Snapshot Sampler::sample() {
    Snapshot s;
    s.tsMs = QDateTime::currentMSecsSinceEpoch();
    const qint64 now = clock_.elapsed();
    s.intervalS = prevMs_ < 0 ? 0 : double(now - prevMs_) / 1000.0;
    prevMs_ = now;
    error_.clear();
    if (!dumpSockets(s.sockets, &error_))
        return s;

    QSet<quint64> wanted;
    for (const Socket &so : std::as_const(s.sockets))
        if (so.inode)
            wanted.insert(so.inode);
    map_.refresh(wanted);

    QHash<quint64, quint64> bytes;
    QSet<int> pids;
    for (Socket &so : s.sockets) {
        so.pid = map_.pidOf(so.inode);
        if (so.pid)
            pids.insert(so.pid);
        const quint64 b = so.bytesAcked + so.bytesReceived;
        if (so.inode) {
            bytes.insert(so.inode, b);
            auto it = prevBytes_.constFind(so.inode);
            if (it != prevBytes_.cend() && b >= *it)
                so.deltaBytes = b - *it;
        }
    }
    prevBytes_ = std::move(bytes);

    readRouting(s);

    // TUN holders: the process with the device's fd open. A holder whose fds are not readable is found later
    // through its own controller API.
    for (int pid : map_.tunHolders())
        pids.insert(pid);

    // Controller APIs are read only for processes that relay others' traffic (a local peer or a TUN holder),
    // or for every process naming a controller while some TUN has no readable holder.
    QSet<int> peers;
    QHash<QString, int> byLocal; // "ip|port" of TCP listeners and bound UDP -> pid
    for (const Socket &so : std::as_const(s.sockets))
        if (so.pid && (so.state == 10 || so.remotePort == 0))
            byLocal.insert(so.localIp + u'|' + QString::number(so.localPort), so.pid);
    for (const Socket &so : std::as_const(s.sockets))
        if (so.pid && so.remotePort) {
            int peer = byLocal.value(so.remoteIp + u'|' + QString::number(so.remotePort));
            if (!peer)
                peer = byLocal.value(QStringLiteral("0.0.0.0|") + QString::number(so.remotePort));
            if (!peer)
                peer = byLocal.value(QStringLiteral("::|") + QString::number(so.remotePort));
            if (peer && peer != so.pid)
                peers.insert(peer);
        }
    for (int pid : std::as_const(pids))
        s.procs.insert(pid, map_.proc(pid, s.intervalS));
    QSet<QString> heldTuns;
    for (const Proc &p : std::as_const(s.procs))
        for (const QString &t : p.tunIfs)
            heldTuns.insert(t);
    bool orphanTun = false;
    for (const TunDevice &d : std::as_const(s.tuns))
        orphanTun = orphanTun || !heldTuns.contains(d.name);

    const QList<int> all = map_.pids();
    QHash<int, QStringList> candidates;
    for (int pid : all) {
        auto it = apiCandidates_.constFind(pid);
        candidates.insert(pid, it != apiCandidates_.cend() ? *it : apiCandidates(map_.identity(pid)));
    }
    apiCandidates_ = candidates;
    for (auto it = candidates.cbegin(); it != candidates.cend(); ++it) {
        const int pid = it.key();
        if (it->isEmpty() || !(orphanTun || peers.contains(pid) || !s.procs.value(pid).tunIfs.isEmpty()))
            continue;
        if (!s.procs.contains(pid))
            s.procs.insert(pid, map_.proc(pid, s.intervalS));
        Proc &p = s.procs[pid];
        p.apiCandidates = *it;
        ProxyApi m;
        m.pid = pid;
        readProxyApi(m, *it, apiSecret(p));
        const quint64 total = m.upTotal + m.downTotal;
        if (m.apiReadable && s.intervalS > 0 && prevTotals_.contains(pid) && total >= prevTotals_[pid])
            m.rateBps = double(total - prevTotals_[pid]) / s.intervalS;
        if (m.apiReadable)
            prevTotals_[pid] = total;
        s.apis.push_back(m);
    }
    std::sort(s.apis.begin(), s.apis.end(), [](const ProxyApi &a, const ProxyApi &b) { return a.pid < b.pid; });
    for (TunDevice &d : s.tuns) {
        for (const Proc &p : std::as_const(s.procs))
            if (p.tunIfs.contains(d.name)) {
                d.ownerPid = p.pid;
                d.ownerVia = QStringLiteral("fd");
            }
        if (!d.ownerPid)
            for (const ProxyApi &m : std::as_const(s.apis))
                if (m.apiReadable && m.tunEnabled && m.tunDevice == d.name) {
                    d.ownerPid = m.pid;
                    d.ownerVia = QStringLiteral("api");
                }
    }

    const SnmpDelta cur = readTcpSnmp();
    if (haveSnmp_) {
        s.snmp.estabResets = cur.estabResets - std::min(cur.estabResets, prevSnmp_.estabResets);
        s.snmp.outRsts = cur.outRsts - std::min(cur.outRsts, prevSnmp_.outRsts);
        s.snmp.retransSegs = cur.retransSegs - std::min(cur.retransSegs, prevSnmp_.retransSegs);
        s.snmp.attemptFails = cur.attemptFails - std::min(cur.attemptFails, prevSnmp_.attemptFails);
    }
    prevSnmp_ = cur;
    haveSnmp_ = true;
    return s;
}

} // namespace hx::netchain
