// Plain data shared by the network chain collector, analysis and views.
#pragma once

#include <QHash>
#include <QList>
#include <QString>
#include <QStringList>
#include <cstdint>

namespace hx::netchain {

enum class Proto { Tcp, Udp };

// One kernel socket from sock_diag. TCP fields come from tcp_info.
struct Socket {
    Proto proto = Proto::Tcp;
    int family = 4;
    int state = 0; // kernel TCP_* number; UDP reports 7 (close) or 1
    QString localIp;
    quint16 localPort = 0;
    QString remoteIp;
    quint16 remotePort = 0;
    quint64 inode = 0;
    quint32 uid = 0;
    quint32 retrans = 0; // tcpi_total_retrans, lifetime of the socket
    quint32 rttUs = 0;
    quint64 bytesAcked = 0;
    quint64 bytesReceived = 0;
    quint64 deltaBytes = 0; // since the previous sample, same inode
    int pid = 0;            // 0 = owner not readable
    int boundIf = 0;        // SO_BINDTODEVICE ifindex, 0 = not bound
    quint32 mark = 0;       // SO_MARK, only reported to CAP_NET_ADMIN
    bool markKnown = false;
};

struct Proc {
    int pid = 0;
    QString comm;
    QString exe;
    QStringList cmdline;
    double cpuPct = -1; // over the sample interval, one core = 100
    quint64 rssKb = 0;
    int ppid = 0;
    quint32 uid = 0;
    QString parent;            // parent's executable name, to tell same-named processes apart
    QStringList tunIfs;        // TUN devices this process holds a /dev/net/tun fd for (fdinfo iff)
    QStringList apiCandidates; // controller addresses named by its own command line or config
};

// One connection as a clash-compatible controller API lists it.
struct ApiConn {
    QString network;
    QString inbound;
    QString process;
    QString processPath;
    QString host;
    QString dstIp;
    QString srcIp;
    quint16 srcPort = 0;
    quint16 dstPort = 0;
    QStringList chains; // as mihomo lists them: final node first, group last
    QString rule;
    QString rulePayload;
    QString remoteDestination;
    quint64 up = 0;
    quint64 down = 0;
};

struct ApiRule {
    QString type;
    QString payload;
    QString proxy;
};

// What a process's clash-compatible controller API says. Enrichment only: chains are traced without it.
struct ProxyApi {
    int pid = 0;
    QString controller; // "unix:/path" or "http://host:port"
    bool apiReadable = false;
    QString apiError;
    QString mode;
    bool tunEnabled = false;
    QString tunDevice;
    QList<ApiConn> conns;
    QList<ApiRule> rules;
    int ruleCount = 0;
    quint64 upTotal = 0;
    quint64 downTotal = 0;
    double rateBps = -1; // traffic through this core over the interval
};

// One ip rule, every selector the kernel reports.
struct RouteRule {
    int family = 4;
    quint32 priority = 0;
    quint32 table = 0;
    QString iif;
    QString oif;
    QString src;
    int srcLen = 0;
    QString dst;
    int dstLen = 0;
    quint32 fwmark = 0;
    quint32 fwmask = 0;
    quint16 dportLo = 0;
    quint16 dportHi = 0;
    int suppressPrefixlen = -1;
    quint32 gotoPriority = 0;
    bool invert = false;
    int action = 0; // FR_ACT_*: 1 lookup, 2 goto, 3 nop, 6.. blackhole / unreachable / prohibit
};

// One route of any table (ip route show table all).
struct Route {
    int family = 4;
    quint32 table = 254;
    QString dst; // empty = default
    int dstLen = 0;
    int oif = 0;
    int type = 1; // RTN_*: 1 unicast, 2 local, 6 blackhole, 7 unreachable, 8 prohibit, 9 throw
    QString gateway;
    quint32 metric = 0;
};

struct IfAddr {
    QString ip;
    int prefix = 0;
};

// One network interface as routing sees it: kind from sysfs, addresses from netlink.
struct Iface {
    int index = 0;
    QString name;
    QString kind; // wifi | ethernet | tun | bridge | wireguard | virtual | loopback
    bool up = false;
    QList<IfAddr> addrs;
};

struct TunDevice {
    QString name;
    int ifindex = 0;
    bool up = false;
    QList<quint32> routeTables; // tables whose default route leaves through it
    int ownerPid = 0;           // process holding its fd
    QString ownerVia;           // fd (fdinfo iff) | api (the process's controller says so) | empty: unknown
};

// One network interface's counters and rates (the 网卡 section).
struct Nic {
    QString name;
    QString kind; // wifi | ethernet | tun | bridge | virtual | loopback
    bool up = false;
    quint64 rxBytes = 0;
    quint64 txBytes = 0;
    double rxBps = -1;
    double txBps = -1;
    int ifindex = 0;
    bool carrier = false; // link detected (cable, associated, peer present)
    QString operstate;    // up | down | dormant | unknown ...
    QString master;       // bridge this interface is a port of
    int ports = 0;        // for a bridge: interfaces attached to it
    QStringList addrs;    // IPv4 "a.b.c.d/len"
};

// A default route (ip route show default, every table).
struct DefaultRoute {
    int family = 4;
    quint32 table = 254;
    int ifindex = 0;
    QString gateway;
    quint32 metric = 0;
};

struct SnmpDelta {
    quint64 estabResets = 0;
    quint64 outRsts = 0;
    quint64 retransSegs = 0;
    quint64 attemptFails = 0;
};

// Everything one refresh saw. Pure input to analyze(); fixtures are this as JSON.
struct Snapshot {
    qint64 tsMs = 0;
    double intervalS = 0;
    QList<Socket> sockets;
    QHash<int, Proc> procs;
    QList<ProxyApi> apis;
    QList<TunDevice> tuns;
    QList<RouteRule> rules;
    QList<Route> routes;
    QList<Iface> ifaces;
    SnmpDelta snmp;
};

// One hop of a traced chain. `via`, `inferred` and `evidence` describe how this hop was reached from the
// previous one.
struct Hop {
    QString kind; // process | tun | iface | internet | lan | local | unknown
    QString label;
    QString detail;
    int pid = 0;
    QString via;
    bool inferred = false;
    QString evidence;
};

// A chain from the process that opened the connections (first hop) to its tail. status ok ends at internet,
// lan or local; broken ends at the last hop reached with `reason`; loop's last hop is the one it returned to.
struct Chain {
    QString head; // node id of the first hop: "pid:N", "uid:N", "src:IP"
    QList<Hop> hops;
    int conns = 0;
    quint64 bytes = 0;
    QString rule;
    double rateBps = 0; // kernel bytes of the head's sockets over the interval
    QString status;     // ok | broken | loop
    QString reason;     // broken
    int returnsTo = -1; // loop: index of the hop it returned to
    QStringList targets;
    bool inferred = false; // some hop was inferred
};

struct ProcGroup {
    QString key;
    QString name;
    QString exe;
    QList<int> pids;
    int conns = 0;
    int tcp = 0;
    int udp = 0;
    int closeWait = 0;
    int synSent = 0;
    quint32 retrans = 0;
    int socketsWithRetrans = 0;
    double avgRttMs = -1;
    double rateBps = 0;
    QList<Chain> chains;
};

struct HostRow {
    QString host;
    int conns = 0;
    QStringList procs;
    QString via;
    quint32 retrans = 0;
    double rttMs = -1;
};

struct Warning {
    QString kind;     // proxy_over_proxy | loop | broken | storm | retrans | resets | cpu_burn
    QString severity; // high | medium | info
    QString title;
    QString detail;
    QList<int> pids;
};

struct ProxySummary {
    int pid = 0;
    QString name;
    QString controller;
    bool apiReadable = false;
    QString mode;
    QString tun;
    int conns = 0;
    double cpuPct = -1;
    double rateBps = -1;
    QString capturedBy; // TUN device that re-captures its outbound, if any
    int ruleCount = 0;
    int inbound = 0; // connections other processes send through it
};

struct Report {
    qint64 tsMs = 0;
    double intervalS = 0;
    QList<Warning> warnings;
    QList<ProcGroup> groups;
    QList<HostRow> hosts;
    QList<ProxySummary> proxies;
    QList<TunDevice> tuns;
    QList<Chain> chains; // every traced chain, head to tail
    int totalSockets = 0;
    int unresolvedSockets = 0;
};

} // namespace hx::netchain
