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
};

struct Proc {
    int pid = 0;
    QString comm;
    QString exe;
    QStringList cmdline;
    double cpuPct = -1; // over the sample interval, one core = 100
    quint64 rssKb = 0;
};

struct MihomoConn {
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

struct MihomoRule {
    QString type;
    QString payload;
    QString proxy;
};

// A running mihomo/clash core, with what its config and REST API say.
struct MihomoInstance {
    int pid = 0;
    QString name; // display name: "Verge mihomo", "BotArk mihomo", ...
    QString configPath;
    QString controller; // "unix:/path" or "http://host:port", empty if none
    bool apiReadable = false;
    QString apiError;
    QString mode;
    bool tunEnabled = false;
    QString tunDevice;
    bool tunAutoRoute = false;
    quint32 routingMark = 0;
    QString interfaceName;
    QList<quint16> listenPorts;
    QList<MihomoConn> conns;
    QList<MihomoRule> rules;
    int ruleCount = 0;
    quint64 upTotal = 0;
    quint64 downTotal = 0;
    double rateBps = -1; // traffic through this core over the interval
};

struct RouteRule {
    quint32 priority = 0;
    quint32 table = 0;
    QString iif;
    quint32 fwmark = 0;
    quint32 fwmask = 0;
    bool invert = false;
    int action = 0; // FR_ACT_*
};

struct TunDevice {
    QString name;
    int ifindex = 0;
    bool up = false;
    QList<quint32> routeTables; // tables whose default route leaves through it
    bool capturesLocal = false; // a policy rule sends local traffic to such a table
    QList<quint32> exemptMarks; // fwmarks routed around it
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
    QList<MihomoInstance> proxies;
    QList<TunDevice> tuns;
    QList<RouteRule> rules;
    SnmpDelta snmp;
};

struct Hop {
    QString kind; // process | proxy | tun | node | target | direct | local
    QString label;
    QString detail;
    int pid = 0; // the process behind a process, proxy, tun (its owner) or local hop
};

struct Chain {
    QList<Hop> hops;
    int conns = 0;
    quint64 bytes = 0;
    QString rule;
    double rateBps = 0; // kernel bytes of this chain's sockets over the interval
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
    QString kind;     // proxy_over_proxy | loop | storm | retrans | resets | cpu_burn | rule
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
};

struct Report {
    qint64 tsMs = 0;
    double intervalS = 0;
    QList<Warning> warnings;
    QList<ProcGroup> groups;
    QList<HostRow> hosts;
    QList<ProxySummary> proxies;
    QList<TunDevice> tuns;
    int totalSockets = 0;
    int unresolvedSockets = 0;
    // Whether the TUN owner's live rules contain PROCESS-NAME,mihomo,DIRECT.
    // -1 unknown (API not readable), 0 no, 1 yes.
    int mihomoDirectRule = -1;
};

} // namespace hx::netchain
