#include "sampler.h"

#include "mihomo.h"
#include "netlink.h"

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

void Sampler::readTuns(Snapshot &s) {
    QString err;
    dumpRouteRules(s.rules, &err);
    const QDir net(QStringLiteral("/sys/class/net"));
    for (const QString &name : net.entryList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::System)) {
        if (!QFile::exists(net.filePath(name + QStringLiteral("/tun_flags"))))
            continue;
        TunDevice d;
        d.name = name;
        QFile idx(net.filePath(name + QStringLiteral("/ifindex")));
        if (idx.open(QIODevice::ReadOnly))
            d.ifindex = idx.readAll().trimmed().toInt();
        QFile flags(net.filePath(name + QStringLiteral("/flags")));
        if (flags.open(QIODevice::ReadOnly))
            d.up = flags.readAll().trimmed().toUInt(nullptr, 16) & 0x1;
        d.routeTables = defaultRouteTablesVia(d.ifindex);
        quint32 capturePrio = UINT32_MAX;
        for (const RouteRule &r : std::as_const(s.rules))
            if (r.action == 1 && d.routeTables.contains(r.table) && (r.iif.isEmpty() || r.iif == QLatin1String("lo"))) {
                d.capturesLocal = true;
                capturePrio = std::min(capturePrio, r.priority);
            }
        for (const RouteRule &r : std::as_const(s.rules))
            if (r.fwmark && !d.routeTables.contains(r.table) && r.priority < capturePrio &&
                !d.exemptMarks.contains(r.fwmark))
                d.exemptMarks.push_back(r.fwmark);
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

    // Proxy cores are found among all processes: a root-run core owns no readable socket.
    const QList<int> all = map_.pids();
    QHash<int, bool> cores;
    for (int pid : all) {
        auto it = isCore_.constFind(pid);
        const bool core = it != isCore_.cend() ? *it : isMihomoProc(map_.identity(pid));
        cores.insert(pid, core);
        if (core)
            pids.insert(pid);
    }
    isCore_ = std::move(cores);
    for (int pid : std::as_const(pids))
        s.procs.insert(pid, map_.proc(pid, s.intervalS));

    for (const Proc &p : std::as_const(s.procs)) {
        if (!isMihomoProc(p))
            continue;
        MihomoInstance m = describeMihomo(p);
        readMihomoApi(m, mihomoSecret(p));
        const quint64 total = m.upTotal + m.downTotal;
        if (m.apiReadable && s.intervalS > 0 && prevTotals_.contains(p.pid) && total >= prevTotals_[p.pid])
            m.rateBps = double(total - prevTotals_[p.pid]) / s.intervalS;
        if (m.apiReadable)
            prevTotals_[p.pid] = total;
        s.proxies.push_back(m);
    }
    std::sort(s.proxies.begin(), s.proxies.end(),
              [](const MihomoInstance &a, const MihomoInstance &b) { return a.pid < b.pid; });

    readTuns(s);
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
