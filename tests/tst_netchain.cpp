#include "core/netchain/analyze.h"
#include "core/netchain/json.h"
#include "core/netchain/netlink.h"
#include "core/netchain/nics.h"
#include "core/netchain/procmap.h"
#include "core/netchain/proxyapi.h"
#include "core/netchain/sampler.h"

#include <QJsonObject>

#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTest>
#include <QThread>

using namespace hx::netchain;

class TestNetChain : public QObject {
    Q_OBJECT
private slots:
    void parseControllerApi() {
        ProxyApi m;
        parseApiConfigs(R"({"mode":"rule","mixed-port":12333,"tun":{"enable":true,"device":"tun7"}})", m);
        QVERIFY(m.tunEnabled);
        QCOMPARE(m.tunDevice, QStringLiteral("tun7"));
        parseApiConnections(
            R"({"uploadTotal":10,"downloadTotal":20,"connections":[{"metadata":{"network":"tcp","sourceIP":"127.0.0.1","sourcePort":"35010","destinationPort":"443","host":"app.example","inboundName":"DEFAULT-MIXED","remoteDestination":"203.0.113.9"},"chains":["n","g"],"rule":"Match","upload":1,"download":2}]})",
            m);
        QCOMPARE(m.conns.size(), 1);
        QCOMPARE(m.conns[0].srcPort, quint16(35010));
        QCOMPARE(m.conns[0].remoteDestination, QStringLiteral("203.0.113.9"));
        QCOMPARE(m.downTotal, quint64(20));
    }

    // The controller comes from the process's own command line, not its name.
    void controllerFromCommandLine() {
        Proc p;
        p.comm = QStringLiteral("anything");
        p.cmdline = {QStringLiteral("/opt/x"), QStringLiteral("-ext-ctl"), QStringLiteral(":9097")};
        QCOMPARE(apiCandidates(p), QStringList{QStringLiteral("http://127.0.0.1:9097")});
        p.cmdline = {QStringLiteral("/opt/x")};
        QVERIFY(apiCandidates(p).isEmpty());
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

    // The real machine, read-only: every chain ends somewhere and says how.
    void liveSampleTracesEveryChain() {
        Sampler sampler;
        sampler.sample();
        const Snapshot s = sampler.sample();
        QVERIFY2(sampler.lastError().isEmpty(), qPrintable(sampler.lastError()));
        const Report r = analyze(s);
        for (const Chain &c : r.chains) {
            QVERIFY(c.status == QLatin1String("ok") || c.status == QLatin1String("broken") ||
                    c.status == QLatin1String("loop"));
            QVERIFY(c.hops.size() >= 2);
            if (c.status == QLatin1String("loop"))
                QVERIFY(c.returnsTo >= 0 && c.returnsTo < c.hops.size() - 1);
            if (c.status == QLatin1String("broken"))
                QVERIFY(!c.reason.isEmpty());
        }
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
