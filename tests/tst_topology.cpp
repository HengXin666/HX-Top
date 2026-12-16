#include "core/netchain/analyze.h"
#include "core/netchain/json.h"
#include "core/netchain/topology.h"
#include "netchain_machine.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <QTest>

#include <algorithm>

using namespace hx::netchain;

namespace {

Nic nic(const QString &name, const QString &kind, int ifindex, bool carrier, double rx, double tx,
        const QStringList &addrs = {}, const QString &master = {}) {
    Nic n;
    n.name = name;
    n.kind = kind;
    n.ifindex = ifindex;
    n.up = true;
    n.carrier = carrier;
    n.operstate = carrier ? QStringLiteral("up") : QStringLiteral("down");
    n.rxBps = rx;
    n.txBps = tx;
    n.rxBytes = n.txBytes = 1000;
    n.addrs = addrs;
    n.master = master;
    return n;
}

// The fixture machine's interfaces: Wi-Fi up, cable unplugged, the TUN, one idle bridge with a port.
QList<Nic> machineNics() {
    return {nic(QStringLiteral("wlo1"), QStringLiteral("wifi"), 3, true, 120000, 30000,
                {QStringLiteral("192.168.5.189/24")}),
            nic(QStringLiteral("enp108s0"), QStringLiteral("ethernet"), 2, false, 0, 0),
            nic(QStringLiteral("Mihomo"), QStringLiteral("tun"), 31, true, 5000, 2000),
            nic(QStringLiteral("docker0"), QStringLiteral("bridge"), 7, false, 0, 0, {QStringLiteral("172.17.0.1/16")}),
            nic(QStringLiteral("veth1"), QStringLiteral("virtual"), 8, true, 0, 0, {}, QStringLiteral("docker0")),
            nic(QStringLiteral("virbr0"), QStringLiteral("bridge"), 9, false, 0, 0),
            nic(QStringLiteral("lo"), QStringLiteral("loopback"), 1, false, 800, 800, {QStringLiteral("127.0.0.1/8")})};
}

QList<DefaultRoute> machineRoutes() {
    DefaultRoute main;
    main.ifindex = 3;
    main.gateway = QStringLiteral("192.168.5.1");
    main.metric = 600;
    DefaultRoute tun;
    tun.table = 2022;
    tun.ifindex = 31;
    return {main, tun};
}

Topology machine(const TopoLimits &lim = {}) {
    const Snapshot s = fixture::machine();
    return buildTopology(s, analyze(s), machineNics(), machineRoutes(), lim);
}

const TopoNode *nodeById(const Topology &t, const QString &id) {
    for (const TopoNode &n : t.nodes)
        if (n.id == id)
            return &n;
    return nullptr;
}
const TopoNode *nodeByLabel(const Topology &t, const QString &label) {
    for (const TopoNode &n : t.nodes)
        if (n.label == label)
            return &n;
    return nullptr;
}
const TopoEdge *edgeOf(const Topology &t, const QString &from, const QString &to) {
    for (const TopoEdge &e : t.edges)
        if (e.from == from && e.to == to)
            return &e;
    return nullptr;
}

} // namespace

class TestTopology : public QObject {
    Q_OBJECT
private slots:
    void flowRunsLeftToRight() {
        const Topology t = machine();
        const TopoNode *botark = nodeByLabel(t, QStringLiteral("botark"));
        const TopoNode *proxy = nodeByLabel(t, QStringLiteral("mihomo ← botark"));
        const TopoNode *tun = nodeById(t, QStringLiteral("if:Mihomo"));
        const TopoNode *verge = nodeByLabel(t, QStringLiteral("verge-mihomo"));
        const TopoNode *wifi = nodeById(t, QStringLiteral("if:wlo1"));
        const TopoNode *gw = nodeById(t, QStringLiteral("gw:192.168.5.1"));
        const TopoNode *inet = nodeById(t, QStringLiteral("internet"));
        QVERIFY(botark && proxy && tun && verge && wifi && gw && inet);
        QVERIFY(botark->layer < proxy->layer);
        QVERIFY(proxy->layer < tun->layer);
        QVERIFY(tun->layer < verge->layer);
        QVERIFY(verge->layer < wifi->layer);
        QCOMPARE(gw->layer, wifi->layer + 1);
        QCOMPARE(inet->layer, wifi->layer + 2);
        QCOMPARE(t.uplink, QStringLiteral("wlo1"));
    }

    void proxyOverProxyIsALoopWire() {
        const Topology t = machine();
        const TopoNode *proxy = nodeByLabel(t, QStringLiteral("mihomo ← botark"));
        QVERIFY(proxy);
        const TopoEdge *e = edgeOf(t, proxy->id, QStringLiteral("if:Mihomo"));
        QVERIFY(e);
        QVERIFY(e->loop);
        QVERIFY(proxy->warn);
        QVERIFY(nodeById(t, QStringLiteral("if:Mihomo"))->warn);
        // The core that owns the TUN receives it and is not itself flagged.
        const TopoNode *verge = nodeByLabel(t, QStringLiteral("verge-mihomo"));
        QVERIFY(!verge->warn);
        const TopoEdge *in = edgeOf(t, QStringLiteral("if:Mihomo"), verge->id);
        QVERIFY(in);
        QCOMPARE(in->bps, 7000.0);
        QVERIFY(!in->loop);
        QVERIFY(!t.warnings.isEmpty());
    }

    // The root core's own sockets are unreadable and folded onto it: still one node, the relay.
    void foldedRootCoreIsOneNode() {
        const Topology t = machine();
        int verge = 0;
        for (const TopoNode &n : t.nodes)
            if (n.label == QLatin1String("verge-mihomo")) {
                verge++;
                QCOMPARE(n.kind, QStringLiteral("proxy"));
            }
        QCOMPARE(verge, 1);
    }

    // A local service that only answers (an editor's server, a dev server) is a program, not a relay.
    // A relay passes traffic on, answers a controller API or holds a TUN.
    void localServiceIsNotARelay() {
        Snapshot s = fixture::machine();
        s.procs.insert(700, fixture::proc(700, "code"));
        s.procs.insert(710, fixture::proc(710, "hxb"));
        s.sockets << fixture::listener(700, 1000, "127.0.0.1", 3000);
        fixture::pair(s, 710, 47000, 700, 1000, 3000);
        // the user core keeps its controller but its own outbound is gone
        s.sockets.erase(
            std::remove_if(s.sockets.begin(), s.sockets.end(),
                           [](const Socket &so) { return so.pid == fixture::kPxyCore && so.localPort == 46000; }),
            s.sockets.end());
        const Report r = analyze(s);
        QSet<int> relays;
        for (const ProxySummary &ps : r.proxies)
            relays.insert(ps.pid);
        QVERIFY(!relays.contains(700));
        QVERIFY(relays.contains(fixture::kBotarkCore)); // passes traffic on, no controller
        QVERIFY(relays.contains(fixture::kPxyCore));    // controller only
        QVERIFY(relays.contains(fixture::kVerge));      // TUN holder
        const Topology t = buildTopology(s, r, machineNics(), machineRoutes());
        QVERIFY(!nodeById(t, QStringLiteral("proxy:700")));
        const TopoNode *hxb = nodeByLabel(t, QStringLiteral("hxb"));
        QVERIFY(hxb);
        QVERIFY(edgeOf(t, hxb->id, QStringLiteral("if:lo")));
    }

    void linkStateAndRates() {
        const Topology t = machine();
        const TopoEdge *wifi = edgeOf(t, QStringLiteral("if:wlo1"), QStringLiteral("gw:192.168.5.1"));
        QVERIFY(wifi && wifi->up);
        QCOMPARE(wifi->bps, 150000.0);
        QVERIFY(nodeById(t, QStringLiteral("internet"))->up);
        const TopoEdge *cable = edgeOf(t, QStringLiteral("if:enp108s0"), QStringLiteral("internet"));
        QVERIFY(cable);
        QVERIFY(!cable->up);
        QCOMPARE(cable->state, QStringLiteral("无载波"));
        // Bridges without a link fold into one idle node, whatever their names; ports never become nodes.
        QVERIFY(!nodeById(t, QStringLiteral("if:docker0")));
        QVERIFY(!nodeById(t, QStringLiteral("if:virbr0")));
        QVERIFY(!nodeById(t, QStringLiteral("if:veth1")));
        const TopoNode *idle = nodeById(t, QStringLiteral("if:idle-bridges"));
        QVERIFY(idle && !idle->up);
        const TopoEdge *fwd = edgeOf(t, idle->id, QStringLiteral("if:wlo1"));
        QVERIFY(fwd && !fwd->up);
        // A program talking to a proxy port: a live wire with the kernel's byte rate.
        const TopoNode *firefox = nodeByLabel(t, QStringLiteral("firefox"));
        const TopoEdge *toVerge = edgeOf(t, firefox->id, nodeByLabel(t, QStringLiteral("verge-mihomo"))->id);
        QVERIFY(toVerge && toVerge->up);
        QVERIFY(toVerge->conns > 0);
        QVERIFY(toVerge->bps > 0);
    }

    void programsFoldPastTheLimit() {
        TopoLimits lim;
        lim.programs = 0;
        const Topology t = machine(lim);
        QCOMPARE(t.programsShown, 0);
        QVERIFY(t.programsTotal > 1);
        const TopoNode *others = nodeById(t, QStringLiteral("others"));
        QVERIFY(others);
        QCOMPARE(others->label, QStringLiteral("其他 %1 个程序").arg(t.programsTotal));
        // Its wires are the folded programs' wires.
        bool wired = false;
        for (const TopoEdge &e : t.edges)
            wired = wired || e.from == others->id;
        QVERIFY(wired);
    }

    void jsonIsAGraph() {
        const Topology t = machine();
        const QJsonObject o = QJsonDocument::fromJson(QByteArray::fromStdString(topologyJson(t))).object();
        QCOMPARE(o["schema"].toString(), QStringLiteral("hx-top/1"));
        QSet<QString> ids;
        for (const auto &v : o["nodes"].toArray()) {
            const QString id = v.toObject()["id"].toString();
            QVERIFY(!ids.contains(id));
            ids.insert(id);
        }
        QVERIFY(!o["edges"].toArray().isEmpty());
        for (const auto &v : o["edges"].toArray()) {
            const QJsonObject e = v.toObject();
            QVERIFY(ids.contains(e["from"].toString()));
            QVERIFY(ids.contains(e["to"].toString()));
            QVERIFY(e["from"].toString() != e["to"].toString());
        }
        // Rows inside a column are a permutation 0..n-1.
        QHash<int, QSet<int>> rows;
        for (const TopoNode &n : t.nodes) {
            QVERIFY(!rows[n.layer].contains(n.order));
            rows[n.layer].insert(n.order);
        }
    }

    void replayWithoutInterfaces() {
        // `net topology --snapshot-in` has no interface list: the TUN still comes from the snapshot.
        const Snapshot s = fixture::machine();
        const Topology t = buildTopology(s, analyze(s), {}, {});
        QVERIFY(nodeById(t, QStringLiteral("if:Mihomo")));
        QVERIFY(edgeOf(t, nodeByLabel(t, QStringLiteral("mihomo ← botark"))->id, QStringLiteral("if:Mihomo")));
    }
};

QTEST_GUILESS_MAIN(TestTopology)
#include "tst_topology.moc"
