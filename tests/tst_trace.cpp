#include "core/netchain/analyze.h"
#include "core/netchain/json.h"
#include "core/netchain/procmap.h"
#include "core/netchain/routing.h"
#include "core/netchain/trace.h"
#include "netchain_machine.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QTest>

using namespace hx::netchain;
using namespace fixture;

namespace {

QString path(const Chain &c) {
    QStringList t;
    for (const Hop &h : c.hops)
        t << h.kind + u':' + h.label;
    return t.join(QStringLiteral(" > "));
}

QList<Chain> from(const Trace &t, int pid) {
    QList<Chain> out;
    for (const Chain &c : t.chains)
        if (c.head == QStringLiteral("pid:%1").arg(pid))
            out << c;
    return out;
}

const Chain *only(const Trace &t, int pid) {
    static QList<Chain> keep;
    keep = from(t, pid);
    if (keep.size() != 1) {
        for (const Chain &c : keep)
            qWarning("%s", qPrintable(path(c)));
        return nullptr;
    }
    return &keep.first();
}

} // namespace

class TestTrace : public QObject {
    Q_OBJECT
private slots:
    void routingFollowsPolicyRules() {
        Snapshot s;
        network(s);
        Packet p;
        p.src = QStringLiteral("192.168.5.189");
        p.dst = QStringLiteral("93.184.216.34");
        p.dport = 443;
        // Bound to the Wi-Fi address: main table's default (the suppress rule skips it once, then main).
        RouteResult r = routeLookup(s.rules, s.routes, p);
        QVERIFY(r.found);
        QCOMPARE(r.oif, 3);
        QCOMPARE(r.table, 254u);
        // Unbound source: the TUN's table.
        p.src = QStringLiteral("0.0.0.0");
        r = routeLookup(s.rules, s.routes, p);
        QCOMPARE(r.oif, 31);
        // DNS skips the suppress rule's inversion but still lands in the TUN.
        p.dport = 53;
        QCOMPARE(routeLookup(s.rules, s.routes, p).oif, 31);
        // LAN destinations take the main table's prefix route.
        p.dst = QStringLiteral("192.168.5.1");
        p.dport = 80;
        QCOMPARE(routeLookup(s.rules, s.routes, p).oif, 3);
    }

    void directProcessToInternet() {
        const Trace t = traceChains(machine());
        const Chain *c = only(t, kCurl);
        QVERIFY(c);
        QCOMPARE(path(*c), QStringLiteral("process:curl > iface:wlo1 > internet:互联网"));
        QCOMPARE(c->status, QStringLiteral("ok"));
        QVERIFY(!c->inferred);
        QVERIFY(c->hops[1].evidence.contains(QStringLiteral("一致")));
    }

    void processThroughLocalProxyToInternet() {
        const Trace t = traceChains(machine());
        const Chain *c = only(t, kPython);
        QVERIFY(c);
        QCOMPARE(path(*c), QStringLiteral("process:python > process:mihomo ← hx-pxyd > iface:wlo1 > internet:互联网"));
        QCOMPARE(c->hops[1].via, QStringLiteral("127.0.0.1:7890"));
        QVERIFY(!c->inferred); // the peer socket and the API's dialled address match exactly
        QCOMPARE(c->targets.value(0), QStringLiteral("chat.example"));
    }

    void unreadableRootCoreIsFoldedAndMatchedByItsApi() {
        const Trace t = traceChains(machine());
        const Chain *c = only(t, kFirefox);
        QVERIFY(c);
        QCOMPARE(path(*c), QStringLiteral("process:firefox > process:verge-mihomo > iface:wlo1 > internet:互联网"));
        // Its socket is root's, but its own API lists the flow by firefox's source port: not a guess.
        QVERIFY(!c->hops[1].inferred);
        QVERIFY(c->hops[1].evidence.contains(QStringLiteral("代理 API")));
        QVERIFY(c->rule.contains(QStringLiteral("node-a")));
    }

    // A root socket the core's API knows nothing about is not pinned on the core.
    void unvouchedRootSocketStaysUnattributed() {
        Snapshot s = machine();
        s.sockets << sock(0, 0, "192.168.5.189", 51000, "192.168.5.1", 53, 1, 100, 3);
        const Trace t = traceChains(s);
        bool found = false;
        for (const Chain &c : t.chains)
            if (c.head == QLatin1String("uid:0")) {
                found = true;
                QCOMPARE(path(c), QStringLiteral("process:uid 0 的进程 > iface:wlo1 > lan:局域网"));
            }
        QVERIFY(found);
        for (const Chain &c : from(t, kVerge))
            QVERIFY(c.hops.last().kind != QLatin1String("lan"));
    }

    // A client of a port whose owner is unreadable stops there and says so, instead of fanning out.
    void unreadablePeerIsABreakNotAGuess() {
        Snapshot s = machine();
        s.procs.insert(950, proc(950, "client"));
        s.sockets << listener(0, 0, "127.0.0.1", 38130);
        pair(s, 950, 48000, 0, 0, 38130);
        s.sockets << sock(0, 0, "192.168.5.189", 51001, "192.168.5.1", 53, 1, 100, 3);
        const Trace t = traceChains(s);
        const Chain *c = only(t, 950);
        QVERIFY(c);
        QCOMPARE(c->status, QStringLiteral("broken"));
        QCOMPARE(c->hops[c->hops.size() - 2].label, QStringLiteral("uid 0 的进程"));
        QVERIFY(c->reason.startsWith(QStringLiteral("permission:")));
    }

    void tunCaptureGoesToTheTunHolder() {
        const Trace t = traceChains(machine());
        const Chain *c = only(t, kChrome);
        QVERIFY(c);
        QCOMPARE(path(*c),
                 QStringLiteral("process:chrome > tun:Mihomo > process:verge-mihomo > iface:wlo1 > internet:互联网"));
        QVERIFY(c->hops[1].evidence.contains(QStringLiteral("198.18.0.1")));
        QCOMPARE(c->targets.value(0), QStringLiteral("example.com"));
    }

    void proxyOverProxyTwoCores() {
        const Snapshot s = machine();
        const Trace t = traceChains(s);
        const Chain *c = only(t, kBotark);
        QVERIFY(c);
        QCOMPARE(path(*c), QStringLiteral("process:botark > process:mihomo ← botark > tun:Mihomo > "
                                          "process:verge-mihomo > iface:wlo1 > internet:互联网"));
        const Report r = analyze(s);
        bool warned = false;
        for (const Warning &w : r.warnings)
            warned =
                warned ||
                (w.kind == QLatin1String("proxy_over_proxy") && w.title.contains(QStringLiteral("mihomo ← botark")) &&
                 w.title.contains(QStringLiteral("verge-mihomo")) && w.detail.contains(QStringLiteral("ProcessName")));
        QVERIFY(warned);
    }

    void sourceOnlyTheApiSeesIsAHead() {
        const Trace t = traceChains(machine());
        bool found = false;
        for (const Chain &c : t.chains)
            if (c.head == QLatin1String("src:172.17.0.2")) {
                found = true;
                QCOMPARE(c.status, QStringLiteral("ok"));
                QCOMPARE(c.hops[1].label, QStringLiteral("Mihomo"));
                QCOMPARE(c.hops.last().kind, QStringLiteral("internet"));
            }
        QVERIFY(found);
    }

    void loopReturningToTheTunHolder() {
        Snapshot s;
        s.intervalS = 1;
        network(s, "tun9", 700, "fd");
        s.procs.insert(700, proc(700, "core", 1000, "", {QStringLiteral("tun9")}));
        s.procs.insert(710, proc(710, "app"));
        // the core's own outbound has a source on its TUN: it comes straight back to itself
        s.sockets << sock(710, 1000, "198.18.0.1", 41000, "198.18.0.9", 443)
                  << sock(700, 1000, "198.18.0.1", 47000, "203.0.113.5", 443);
        const Trace t = traceChains(s);
        const Chain *c = only(t, 710);
        QVERIFY(c);
        QCOMPARE(c->status, QStringLiteral("loop"));
        QCOMPARE(path(*c), QStringLiteral("process:app > tun:tun9 > process:core > tun:tun9 > process:core"));
        QCOMPARE(c->hops[c->returnsTo].label, QStringLiteral("core"));
        QCOMPARE(c->returnsTo, 2);
        const Report r = analyze(s);
        QVERIFY(std::any_of(r.warnings.begin(), r.warnings.end(), [](const Warning &w) {
            return w.kind == QLatin1String("loop") && w.title.contains(QStringLiteral("回到了 core"));
        }));
    }

    // The root core's own connection routed back into its own TUN: no client flow leads to it, it is still
    // reported, headed by the core, returning to it.
    void relaysOwnLoopIsNotDropped() {
        Snapshot s = machine();
        s.sockets << sock(0, 0, "198.18.0.1", 47001, "203.0.113.5", 443);
        const Trace t = traceChains(s);
        bool found = false;
        for (const Chain &c : t.chains)
            if (c.head == QStringLiteral("pid:%1").arg(kVerge) && c.status == QLatin1String("loop")) {
                found = true;
                QCOMPARE(path(c), QStringLiteral("process:verge-mihomo > tun:Mihomo > process:verge-mihomo"));
                QCOMPARE(c.returnsTo, 0);
            }
        QVERIFY(found);
        // Every outbound socket is in some chain's first link: nothing is dropped.
        QVERIFY(std::all_of(t.chains.begin(), t.chains.end(), [](const Chain &c) { return c.hops.size() >= 2; }));
    }

    void loopBetweenTwoLocalRelaysWithNoOutsideHead() {
        Snapshot s;
        s.intervalS = 1;
        network(s);
        s.procs.insert(800, proc(800, "relay-a"));
        s.procs.insert(810, proc(810, "relay-b"));
        s.sockets << listener(800, 1000, "127.0.0.1", 9100) << listener(810, 1000, "127.0.0.1", 9000);
        pair(s, 800, 41000, 810, 1000, 9000);
        pair(s, 810, 42000, 800, 1000, 9100);
        const Trace t = traceChains(s);
        QVERIFY(!t.chains.isEmpty());
        for (const Chain &c : t.chains) {
            QCOMPARE(c.status, QStringLiteral("loop"));
            QCOMPARE(c.hops[c.returnsTo].label, c.hops.last().label);
            QCOMPARE(c.hops.size(), 3);
        }
    }

    void brokenChainsSayWhereAndWhy() {
        Snapshot s;
        s.intervalS = 1;
        network(s, "tunX", 0); // nobody holds the TUN
        s.procs.insert(900, proc(900, "lonely"));
        s.procs.insert(910, proc(910, "tunned"));
        s.sockets << sock(900, 1000, "127.0.0.1", 41000, "127.0.0.1", 9999)
                  << sock(910, 1000, "198.18.0.1", 42000, "198.18.0.7", 443);
        const Trace t = traceChains(s);
        const Chain *a = only(t, 900);
        QVERIFY(a);
        QCOMPARE(a->status, QStringLiteral("broken"));
        QVERIFY(a->reason.startsWith(QStringLiteral("unknown_peer:")));
        QCOMPARE(a->hops.first().label, QStringLiteral("lonely"));
        const Chain *b = only(t, 910);
        QVERIFY(b);
        QCOMPARE(b->status, QStringLiteral("broken"));
        QVERIFY(b->reason.startsWith(QStringLiteral("tun_owner_unknown:")));
        QVERIFY(b->reason.contains(QStringLiteral("tunX")));
    }

    void brokenWhenTheRelayShowsNoOutbound() {
        Snapshot s = machine();
        // the root core's outbound sockets vanish: the flows reach it and stop there
        s.sockets.erase(
            std::remove_if(s.sockets.begin(), s.sockets.end(),
                           [](const Socket &so) { return !so.pid && so.localIp != QLatin1String("127.0.0.1"); }),
            s.sockets.end());
        const Trace t = traceChains(s);
        const Chain *c = only(t, kChrome);
        QVERIFY(c);
        QCOMPARE(c->status, QStringLiteral("broken"));
        QCOMPARE(c->hops[c->hops.size() - 2].label, QStringLiteral("verge-mihomo"));
        QCOMPARE(c->hops.last().kind, QStringLiteral("unknown"));
        QVERIFY(c->reason.startsWith(QStringLiteral("permission:")));
    }

    void chainJsonHasHeadHopsTailStatus() {
        Snapshot s = machine();
        s.procs.insert(910, proc(910, "lonely"));
        s.sockets << sock(910, 1000, "127.0.0.1", 41999, "127.0.0.1", 9999);
        const QJsonObject o = QJsonDocument::fromJson(QByteArray::fromStdString(reportJson(analyze(s)))).object();
        const QJsonArray chains = o["chains"].toArray();
        QVERIFY(!chains.isEmpty());
        bool sawOk = false, sawBroken = false;
        for (const auto &v : chains) {
            const QJsonObject c = v.toObject();
            QVERIFY(c.contains("head") && c.contains("hops") && c.contains("tail"));
            if (c["status"] == QLatin1String("ok")) {
                sawOk = true;
                QVERIFY(c["tail"].toObject()["kind"].toString() != QLatin1String("unknown"));
            }
            if (c["status"] == QLatin1String("broken")) {
                sawBroken = true;
                QCOMPARE(c["broken"].toObject()["lastHop"].toObject()["label"].toString(), QStringLiteral("lonely"));
                QCOMPARE(c["broken"].toObject()["reason"].toString(), QStringLiteral("unknown_peer"));
            }
        }
        QVERIFY(sawOk && sawBroken);
    }

    void snapshotRoundTrip() {
        const Snapshot a = machine();
        const Snapshot b = snapshotFromJson(snapshotToJson(a));
        QCOMPARE(b.sockets.size(), a.sockets.size());
        QCOMPARE(b.rules.size(), a.rules.size());
        QCOMPARE(b.ifaces.size(), a.ifaces.size());
        QCOMPARE(b.apis.first().conns.size(), a.apis.first().conns.size());
        QCOMPARE(traceChains(b).chains.size(), traceChains(a).chains.size());
    }

    // A fake /proc: the TUN holder is read from fd links and fdinfo, the parent from status.
    void procMapReadsTunFdAndParent() {
        QTemporaryDir root;
        const QString p = root.path() + QStringLiteral("/4242");
        const QString parent = root.path() + QStringLiteral("/4000");
        QVERIFY(QDir().mkpath(p + QStringLiteral("/fd")) && QDir().mkpath(p + QStringLiteral("/fdinfo")) &&
                QDir().mkpath(parent));
        auto write = [](const QString &f, const QByteArray &d) {
            QFile x(f);
            QVERIFY(x.open(QIODevice::WriteOnly));
            x.write(d);
        };
        write(p + QStringLiteral("/comm"), "core\n");
        write(p + QStringLiteral("/cmdline"), QByteArray("/opt/core\0-d\0/x\0", 16));
        write(p + QStringLiteral("/status"), "Name:\tcore\nPPid:\t4000\nUid:\t1000\t1000\t1000\t1000\n");
        write(p + QStringLiteral("/fdinfo/3"), "pos:\t0\nflags:\t02\niff:\ttun9\n");
        write(parent + QStringLiteral("/cmdline"), QByteArray("/usr/bin/launcher\0", 18));
        QVERIFY(QFile::link(QStringLiteral("/dev/net/tun"), p + QStringLiteral("/fd/3")));
        QVERIFY(QFile::link(QStringLiteral("socket:[777]"), p + QStringLiteral("/fd/4")));
        ProcMap map(root.path());
        map.refresh({777});
        QCOMPARE(map.pidOf(777), 4242);
        QCOMPARE(map.tunHolders(), QList<int>{4242});
        const Proc pr = map.proc(4242, 0);
        QCOMPARE(pr.tunIfs, QStringList{QStringLiteral("tun9")});
        QCOMPARE(pr.ppid, 4000);
        QCOMPARE(pr.uid, 1000u);
        QCOMPARE(pr.parent, QStringLiteral("launcher"));
    }
};

QTEST_GUILESS_MAIN(TestTrace)
#include "tst_trace.moc"
