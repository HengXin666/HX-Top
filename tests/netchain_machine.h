// Synthetic sock_diag / rtnetlink / /proc data for the chain tests: a machine shaped like the owner's
// (a root proxy core holding a TUN, two user cores, policy routing like a TUN auto-route setup).
#pragma once

#include "core/netchain/types.h"

namespace fixture {

using namespace hx::netchain;

inline Socket sock(int pid, quint32 uid, const char *l, quint16 lp, const char *r, quint16 rp, int state = 1,
                   quint64 db = 1000, int bif = 0) {
    static quint64 ino = 5000;
    Socket s;
    s.pid = pid;
    s.uid = uid;
    s.localIp = QString::fromLatin1(l);
    s.localPort = lp;
    s.remoteIp = QString::fromLatin1(r);
    s.remotePort = rp;
    s.state = state;
    s.inode = ++ino;
    s.deltaBytes = db;
    s.boundIf = bif;
    s.family = s.localIp.contains(u':') ? 6 : 4;
    return s;
}

inline Socket listener(int pid, quint32 uid, const char *ip, quint16 port) {
    return sock(pid, uid, ip, port, "0.0.0.0", 0, 10, 0);
}

// A client socket and the accepted socket on the other side, owned by `serverPid` (0 = unreadable).
inline void pair(Snapshot &s, int clientPid, quint16 clientPort, int serverPid, quint32 serverUid, quint16 port,
                 quint64 db = 1000) {
    s.sockets << sock(clientPid, 1000, "127.0.0.1", clientPort, "127.0.0.1", port, 1, db)
              << sock(serverPid, serverUid, "127.0.0.1", port, "127.0.0.1", clientPort, 1, db);
}

inline Proc proc(int pid, const char *comm, quint32 uid = 1000, const char *parent = "", QStringList tunIfs = {}) {
    Proc p;
    p.pid = pid;
    p.comm = QString::fromLatin1(comm);
    p.exe = QStringLiteral("/usr/bin/") + p.comm;
    p.uid = uid;
    p.parent = QString::fromLatin1(parent);
    p.tunIfs = std::move(tunIfs);
    return p;
}

inline ApiConn conn(const char *src, quint16 sp, const char *host, const char *remote, quint16 dp, QStringList chains,
                    const char *rule) {
    ApiConn c;
    c.srcIp = QString::fromLatin1(src);
    c.srcPort = sp;
    c.host = QString::fromLatin1(host);
    c.remoteDestination = QString::fromLatin1(remote);
    c.dstPort = dp;
    c.chains = std::move(chains);
    c.rule = QString::fromLatin1(rule);
    return c;
}

inline Iface iface(int index, const char *name, const char *kind, QList<IfAddr> addrs) {
    return {index, QString::fromLatin1(name), QString::fromLatin1(kind), true, std::move(addrs)};
}

inline Route route(quint32 table, const char *dst, int len, int oif, int type = 1, const char *gw = "") {
    Route r;
    r.table = table;
    r.dst = QString::fromLatin1(dst);
    r.dstLen = len;
    r.oif = oif;
    r.type = type;
    r.gateway = QString::fromLatin1(gw);
    return r;
}

inline RouteRule rule(quint32 prio, int action, quint32 table) {
    RouteRule r;
    r.priority = prio;
    r.action = action;
    r.table = table;
    return r;
}

// Interfaces, routes and the policy rules a TUN with auto-route installs (ip rule of the owner's machine).
inline void network(Snapshot &s, const char *tun = "Mihomo", int tunOwner = 0, const char *ownerVia = "api") {
    s.ifaces = {iface(1, "lo", "loopback", {{QStringLiteral("127.0.0.1"), 8}}), iface(2, "enp108s0", "ethernet", {}),
                iface(3, "wlo1", "wifi", {{QStringLiteral("192.168.5.189"), 24}}),
                iface(7, "docker0", "bridge", {{QStringLiteral("172.17.0.1"), 16}}),
                iface(31, tun, "tun", {{QStringLiteral("198.18.0.1"), 30}})};
    s.routes = {route(254, "", 0, 3, 1, "192.168.5.1"), route(254, "192.168.5.0", 24, 3),
                route(254, "172.17.0.0", 16, 7),        route(2022, "", 0, 31),
                route(255, "127.0.0.0", 8, 1, 2),       route(255, "192.168.5.189", 32, 3, 2),
                route(255, "198.18.0.1", 32, 31, 2)};
    RouteRule toTun = rule(9000, 1, 2022);
    toTun.dst = QStringLiteral("198.18.0.0");
    toTun.dstLen = 30;
    RouteRule mainNoDefault = rule(9001, 1, 254);
    mainNoDefault.invert = true;
    mainNoDefault.dportLo = mainNoDefault.dportHi = 53;
    mainNoDefault.suppressPrefixlen = 0;
    RouteRule fromTun = rule(9001, 2, 0);
    fromTun.iif = QString::fromLatin1(tun);
    fromTun.gotoPriority = 9010;
    RouteRule notLocal = rule(9002, 1, 2022);
    notLocal.iif = QStringLiteral("lo");
    notLocal.invert = true;
    RouteRule unbound = rule(9002, 1, 2022);
    unbound.iif = QStringLiteral("lo");
    unbound.src = QStringLiteral("0.0.0.0");
    unbound.srcLen = 32;
    s.rules = {rule(0, 1, 255),    toTun,   mainNoDefault,    fromTun,
               notLocal,           unbound, rule(9010, 3, 0), rule(32766, 1, 254),
               rule(32767, 1, 253)};
    TunDevice d;
    d.name = QString::fromLatin1(tun);
    d.ifindex = 31;
    d.up = true;
    d.routeTables = {2022};
    d.ownerPid = tunOwner;
    d.ownerVia = tunOwner ? QString::fromLatin1(ownerVia) : QString();
    s.tuns = {d};
}

constexpr int kFirefox = 100, kVerge = 200, kBotarkCore = 300, kBotark = 310, kPxyCore = 400, kPython = 410,
              kCurl = 500, kChrome = 600;

// Root core 200 holds the TUN (its fds are unreadable, its API says so); 300 is a user core whose node
// connection the TUN captures (proxy over proxy); 400 a user core bound to the Wi-Fi.
inline Snapshot machine() {
    Snapshot s;
    s.intervalS = 1;
    network(s, "Mihomo", kVerge, "api");
    s.procs.insert(kFirefox, proc(kFirefox, "firefox"));
    s.procs.insert(kVerge, proc(kVerge, "verge-mihomo", 0, "clash-verge-service"));
    s.procs.insert(kBotarkCore, proc(kBotarkCore, "mihomo", 1000, "botark"));
    s.procs.insert(kBotark, proc(kBotark, "botark"));
    s.procs.insert(kPxyCore, proc(kPxyCore, "mihomo", 1000, "hx-pxyd"));
    s.procs.insert(kPython, proc(kPython, "python"));
    s.procs.insert(kCurl, proc(kCurl, "curl"));
    s.procs.insert(kChrome, proc(kChrome, "chrome"));

    // firefox -> the root core's mixed port; the root core's sockets are unreadable (pid 0, uid 0)
    s.sockets << listener(0, 0, "127.0.0.1", 7897);
    pair(s, kFirefox, 40000, 0, 0, 7897, 4000);
    s.sockets << sock(0, 0, "192.168.5.189", 50000, "203.0.113.10", 443, 1, 4000, 3);
    // chrome: routed into the TUN (fake-ip destination, source on the TUN)
    s.sockets << sock(kChrome, 1000, "198.18.0.1", 41000, "198.18.0.5", 443, 1, 3000);
    s.sockets << sock(0, 0, "192.168.5.189", 50001, "93.184.216.34", 443, 1, 3000, 3);
    // botark -> its own core 300, whose node connection is captured by the TUN
    s.sockets << listener(kBotarkCore, 1000, "127.0.0.1", 20000);
    pair(s, kBotark, 45000, kBotarkCore, 1000, 20000, 2000);
    s.sockets << sock(kBotarkCore, 1000, "198.18.0.1", 42000, "198.51.100.7", 8443, 1, 2000);
    s.sockets << sock(0, 0, "192.168.5.189", 50002, "198.51.100.7", 8443, 1, 2000, 3);
    // python -> core 400, which leaves through the Wi-Fi itself
    s.sockets << listener(kPxyCore, 1000, "127.0.0.1", 7890);
    pair(s, kPython, 43000, kPxyCore, 1000, 7890, 1500);
    s.sockets << sock(kPxyCore, 1000, "192.168.5.189", 46000, "192.0.2.44", 443, 1, 1500, 3);
    // curl: plain direct connection
    s.sockets << sock(kCurl, 1000, "192.168.5.189", 44000, "93.184.216.34", 443, 1, 500);

    ProxyApi verge;
    verge.pid = kVerge;
    verge.apiReadable = true;
    verge.controller = QStringLiteral("unix:/run/core.sock");
    verge.tunEnabled = true;
    verge.tunDevice = QStringLiteral("Mihomo");
    verge.conns = {
        conn("127.0.0.1", 40000, "example.org", "203.0.113.10", 443,
             {QStringLiteral("node-a"), QStringLiteral("group")}, "Match"),
        conn("198.18.0.1", 41000, "example.com", "93.184.216.34", 443, {QStringLiteral("DIRECT")}, "DomainSuffix"),
        conn("198.18.0.1", 42000, "", "198.51.100.7", 8443, {QStringLiteral("DIRECT")}, "ProcessName"),
        conn("172.17.0.2", 39000, "api.example.net", "203.0.113.10", 443,
             {QStringLiteral("node-a"), QStringLiteral("group")}, "Match")};
    ProxyApi pxy;
    pxy.pid = kPxyCore;
    pxy.apiReadable = true;
    pxy.controller = QStringLiteral("unix:/tmp/pxy.sock");
    pxy.conns = {conn("127.0.0.1", 43000, "chat.example", "192.0.2.44", 443, {QStringLiteral("node-b")}, "Match")};
    s.apis = {verge, pxy};
    return s;
}

} // namespace fixture
