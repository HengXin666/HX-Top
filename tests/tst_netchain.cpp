#include "core/netchain/analyze.h"
#include "core/netchain/json.h"
#include "core/netchain/mihomo.h"
#include "core/netchain/netlink.h"
#include "core/netchain/nics.h"
#include "core/netchain/procmap.h"
#include "core/netchain/sampler.h"

#include <QJsonObject>

#include <QCoreApplication>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTest>
#include <QThread>

using namespace hx::netchain;

namespace {
Snapshot loadFixture(const char *name) {
    QFile f(QStringLiteral(NETCHAIN_FIXTURES "/") + QLatin1String(name));
    if (!f.open(QIODevice::ReadOnly))
        qFatal("fixture %s missing", name);
    return snapshotFromJson(QJsonDocument::fromJson(f.readAll()).object());
}
const Warning *find(const Report &r, const QString &kind, const QString &needle = {}) {
    for (const Warning &w : r.warnings)
        if (w.kind == kind && (needle.isEmpty() || w.title.contains(needle) || w.detail.contains(needle)))
            return &w;
    return nullptr;
}
const ProcGroup *group(const Report &r, const QString &name) {
    for (const ProcGroup &g : r.groups)
        if (g.name == name)
            return &g;
    return nullptr;
}
} // namespace

class TestNetChain : public QObject {
    Q_OBJECT
private slots:
    // Recorded from a machine where Verge's TUN re-captures two other mihomo cores.
    void proxyOverProxy() {
        const Report r = analyze(loadFixture("verge-tun-captures.json"));
        const Warning *w = find(r, QStringLiteral("proxy_over_proxy"), QStringLiteral("BotArk mihomo"));
        QVERIFY(w);
        QCOMPARE(w->severity, QStringLiteral("high"));
        QVERIFY(w->detail.contains(QStringLiteral("良心云 > 🇺🇸美国03")));
        QVERIFY(w->detail.contains(QStringLiteral("没有 PROCESS-NAME,mihomo,DIRECT")));
        QVERIFY(find(r, QStringLiteral("proxy_over_proxy"), QStringLiteral("hx-pxy mihomo")));
        QCOMPARE(r.mihomoDirectRule, 0);
        // The core that owns the TUN is never reported as captured.
        for (const ProxySummary &p : r.proxies)
            if (p.name == QLatin1String("Verge mihomo"))
                QVERIFY(p.capturedBy.isEmpty());
    }

    void chainsThroughLocalProxyAndTun() {
        const Report r = analyze(loadFixture("verge-tun-captures.json"));
        const ProcGroup *g = group(r, QStringLiteral("botark"));
        QVERIFY(g);
        // botark -> Verge mixed port -> node -> app.hark.com
        bool viaMixed = false, viaBotarkCore = false;
        for (const Chain &c : g->chains) {
            QStringList kinds;
            for (const Hop &h : c.hops)
                kinds << h.kind;
            if (c.hops.value(1).label == QLatin1String("Verge mihomo") &&
                c.hops.last().label == QLatin1String("app.hark.com")) {
                viaMixed = true;
                QCOMPARE(kinds, (QStringList{"process", "proxy", "node", "target"}));
            }
            if (c.hops.value(1).label == QLatin1String("BotArk mihomo")) {
                viaBotarkCore = true;
                QCOMPARE(c.hops.value(2).kind, QStringLiteral("tun"));
            }
        }
        QVERIFY(viaMixed);
        QVERIFY(viaBotarkCore);
        const ProcGroup *core = group(r, QStringLiteral("BotArk mihomo"));
        QVERIFY(core);
        QCOMPARE(core->chains.first().hops.value(1).label, QStringLiteral("TUN Mihomo"));
        QCOMPARE(core->chains.first().hops.value(2).label, QStringLiteral("良心云 > 🇺🇸美国03|流媒体|0.1x"));
    }

    void stormCpuBurnRetrans() {
        const Report r = analyze(loadFixture("verge-tun-captures.json"));
        const Warning *storm = find(r, QStringLiteral("storm"), QStringLiteral("botark"));
        QVERIFY(storm);
        QVERIFY(storm->detail.contains(QStringLiteral("app.hark.com")));
        const Warning *burn = find(r, QStringLiteral("cpu_burn"), QStringLiteral("Verge mihomo"));
        QVERIFY(burn);
        QVERIFY(burn->title.contains(QStringLiteral("KB/s")));
        QVERIFY(find(r, QStringLiteral("retrans")));
        QVERIFY(find(r, QStringLiteral("resets")));
        // Warnings come most serious first.
        QCOMPARE(r.warnings.first().severity, QStringLiteral("high"));
        QCOMPARE(r.warnings.last().kind, QStringLiteral("rule"));
    }

    // Same machine after the Merge rule is live and the cores are exempt: no double hop.
    void ruleLiveNoDoubleHop() {
        const Report r = analyze(loadFixture("verge-rule-live.json"));
        QCOMPARE(r.mihomoDirectRule, 1);
        QVERIFY(!find(r, QStringLiteral("proxy_over_proxy")));
        QVERIFY(!find(r, QStringLiteral("storm")));
        QVERIFY(!find(r, QStringLiteral("cpu_burn")));
    }

    void loopWhenOwnerCapturesItself() {
        Snapshot s = loadFixture("verge-rule-live.json");
        MihomoInstance &v = s.proxies[0];
        MihomoConn k;
        k.inbound = QStringLiteral("DEFAULT-TUN");
        k.process = QStringLiteral("verge-mihomo");
        k.processPath = s.procs[v.pid].exe;
        k.chains = {QStringLiteral("node-a"), QStringLiteral("node-a")};
        k.host = QStringLiteral("example.com");
        v.conns.push_back(k);
        const Report r = analyze(s);
        QVERIFY(find(r, QStringLiteral("loop"), QStringLiteral("自己的 TUN")));
        QVERIFY(find(r, QStringLiteral("loop"), QStringLiteral("重复经过")));
    }

    void filterByPid() {
        const Report r = filterPid(analyze(loadFixture("verge-tun-captures.json")), 15990);
        QCOMPARE(r.groups.size(), 1);
        QCOMPARE(r.groups.first().name, QStringLiteral("BotArk mihomo"));
        QVERIFY(find(r, QStringLiteral("proxy_over_proxy")));
    }

    void snapshotRoundTrip() {
        const Snapshot a = loadFixture("verge-tun-captures.json");
        const Snapshot b = snapshotFromJson(snapshotToJson(a));
        QCOMPARE(b.sockets.size(), a.sockets.size());
        QCOMPARE(b.proxies.size(), a.proxies.size());
        QCOMPARE(b.proxies[0].conns.size(), a.proxies[0].conns.size());
    }

    void parseMihomoApi() {
        MihomoInstance m;
        parseMihomoConfigs(
            R"({"mode":"rule","mixed-port":12333,"tun":{"enable":true,"device":"Mihomo","auto-route":true}})", m);
        QVERIFY(m.tunEnabled);
        QCOMPARE(m.tunDevice, QStringLiteral("Mihomo"));
        QVERIFY(m.listenPorts.contains(12333));
        parseMihomoConnections(
            R"({"uploadTotal":10,"downloadTotal":20,"connections":[{"metadata":{"network":"tcp","sourceIP":"127.0.0.1","sourcePort":"35010","destinationPort":"443","host":"app.hark.com","inboundName":"DEFAULT-MIXED","process":"botark"},"chains":["n","g"],"rule":"Match","upload":1,"download":2}]})",
            m);
        QCOMPARE(m.conns.size(), 1);
        QCOMPARE(m.conns[0].srcPort, quint16(35010));
        QCOMPARE(m.downTotal, quint64(20));
        parseMihomoRules(
            R"({"rules":[{"type":"ProcessName","payload":"mihomo","proxy":"DIRECT"},{"type":"Match","payload":"","proxy":"g"}]})",
            m);
        QCOMPARE(m.ruleCount, 2);
        QCOMPARE(m.rules.size(), 1);
    }

    // Live kernel: our own listening socket is found by sock_diag and mapped to our pid.
    void liveSockDiagFindsOwnSocket() {
        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost));
        QTcpSocket client;
        client.connectToHost(QHostAddress::LocalHost, server.serverPort());
        QVERIFY(client.waitForConnected(2000));
        QList<Socket> socks;
        QString err;
        QVERIFY2(dumpSockets(socks, &err), qPrintable(err));
        QSet<quint64> wanted;
        quint64 clientInode = 0;
        for (const Socket &s : socks) {
            wanted.insert(s.inode);
            if (s.remotePort == server.serverPort() && s.localPort == client.localPort())
                clientInode = s.inode;
        }
        QVERIFY(clientInode);
        ProcMap map;
        map.refresh(wanted);
        QCOMPARE(map.pidOf(clientInode), int(QCoreApplication::applicationPid()));
        map.refresh(wanted);
        QVERIFY(map.scansLastRefresh() < 50); // steady state does not rescan every pid
    }

    void reportJsonIsTheCliSchema() {
        const Report r = analyze(loadFixture("verge-tun-captures.json"));
        const std::string text =
            reportJson(r, {Nic{QStringLiteral("wlo1"), QStringLiteral("wifi"), true, 10, 20, 1.5, 2.5}});
        QJsonParseError err{};
        const QJsonObject o = QJsonDocument::fromJson(QByteArray::fromStdString(text), &err).object();
        QCOMPARE(err.error, QJsonParseError::NoError);
        QCOMPARE(o.value("schema").toString(), QStringLiteral("hx-top/1"));
        QCOMPARE(o.value("mihomoDirectRule").toBool(true), false);
        QVERIFY(o.value("warnings").toArray().size() >= 5);
        QCOMPARE(o.value("nics").toArray().first().toObject().value("name").toString(), QStringLiteral("wlo1"));
    }

    void nicSamplerSeesLoopback() {
        NicSampler n;
        n.sample();
        QThread::msleep(30);
        const QList<Nic> nics = n.sample();
        QVERIFY(std::any_of(nics.begin(), nics.end(), [](const Nic &x) {
            return x.name == QLatin1String("lo") && x.kind == QLatin1String("loopback") && x.rxBps >= 0;
        }));
    }

    void snmpReads() {
        const SnmpDelta d = readTcpSnmp();
        QVERIFY(d.outRsts + d.estabResets + d.retransSegs + d.attemptFails > 0);
    }
};

QTEST_MAIN(TestNetChain)
#include "tst_netchain.moc"
