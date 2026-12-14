#include "netlink.h"

#include <arpa/inet.h>
#include <cerrno>
#include <cstring>
#include <linux/fib_rules.h>
#include <linux/inet_diag.h>
#include <linux/netlink.h>
#include <linux/rtnetlink.h>
#include <linux/sock_diag.h>
#include <linux/tcp.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <algorithm>
#include <functional>

namespace hx::netchain {
namespace {

class NlSocket {
public:
    explicit NlSocket(int proto) : fd_(::socket(AF_NETLINK, SOCK_RAW | SOCK_CLOEXEC, proto)) {}
    ~NlSocket() {
        if (fd_ >= 0)
            ::close(fd_);
    }
    NlSocket(const NlSocket &) = delete;
    NlSocket &operator=(const NlSocket &) = delete;
    int fd() const { return fd_; }

private:
    int fd_;
};

QString errnoText(const char *what) {
    return QStringLiteral("%1: %2").arg(QLatin1String(what), QString::fromLocal8Bit(strerror(errno)));
}

// Sends one dump request and hands every reply message to `each` until NLMSG_DONE.
bool dumpRequest(int fd, const void *req, size_t len, const std::function<void(const nlmsghdr *)> &each,
                 QString *error) {
    sockaddr_nl sa{};
    sa.nl_family = AF_NETLINK;
    if (::sendto(fd, req, len, 0, reinterpret_cast<sockaddr *>(&sa), sizeof sa) < 0) {
        if (error)
            *error = errnoText("netlink send");
        return false;
    }
    alignas(nlmsghdr) static thread_local char buf[1 << 16];
    for (;;) {
        ssize_t got = ::recv(fd, buf, sizeof buf, 0);
        if (got < 0) {
            if (errno == EINTR)
                continue;
            if (error)
                *error = errnoText("netlink recv");
            return false;
        }
        if (got == 0)
            return true;
        int n = static_cast<int>(got);
        for (auto *h = reinterpret_cast<nlmsghdr *>(buf); NLMSG_OK(h, n); h = NLMSG_NEXT(h, n)) {
            if (h->nlmsg_type == NLMSG_DONE)
                return true;
            if (h->nlmsg_type == NLMSG_ERROR) {
                auto *e = static_cast<nlmsgerr *>(NLMSG_DATA(h));
                if (e->error == 0)
                    continue;
                if (error)
                    *error = QStringLiteral("netlink error %1").arg(-e->error);
                return false;
            }
            each(h);
        }
    }
}

QString ipText(int family, const void *addr) {
    char text[INET6_ADDRSTRLEN] = {};
    ::inet_ntop(family, addr, text, sizeof text);
    QString s = QString::fromLatin1(text);
    if (family == AF_INET6 && s.startsWith(QLatin1String("::ffff:")) && s.count(u'.') == 3)
        s = s.mid(7);
    return s;
}

bool dumpFamily(int fd, int family, int proto, QList<Socket> &out, QString *error) {
    struct {
        nlmsghdr nlh;
        inet_diag_req_v2 r;
    } req{};
    req.nlh.nlmsg_len = sizeof req;
    req.nlh.nlmsg_type = SOCK_DIAG_BY_FAMILY;
    req.nlh.nlmsg_flags = NLM_F_REQUEST | NLM_F_DUMP;
    req.r.sdiag_family = static_cast<__u8>(family);
    req.r.sdiag_protocol = static_cast<__u8>(proto);
    req.r.idiag_states = 0xffffffffu;
    if (proto == IPPROTO_TCP)
        req.r.idiag_ext = 1u << (INET_DIAG_INFO - 1);
    return dumpRequest(
        fd, &req, sizeof req,
        [&](const nlmsghdr *h) {
            auto *m = static_cast<const inet_diag_msg *>(NLMSG_DATA(h));
            Socket s;
            s.proto = proto == IPPROTO_TCP ? Proto::Tcp : Proto::Udp;
            s.family = family == AF_INET ? 4 : 6;
            s.state = m->idiag_state;
            s.localIp = ipText(family, m->id.idiag_src);
            s.localPort = ntohs(m->id.idiag_sport);
            s.remoteIp = ipText(family, m->id.idiag_dst);
            s.remotePort = ntohs(m->id.idiag_dport);
            s.inode = m->idiag_inode;
            s.uid = m->idiag_uid;
            int alen = static_cast<int>(h->nlmsg_len - NLMSG_LENGTH(sizeof(*m)));
            for (auto *a = reinterpret_cast<const rtattr *>(m + 1); RTA_OK(a, alen); a = RTA_NEXT(a, alen)) {
                if (a->rta_type != INET_DIAG_INFO)
                    continue;
                tcp_info ti{};
                std::memcpy(&ti, RTA_DATA(a), std::min<size_t>(sizeof ti, RTA_PAYLOAD(a)));
                s.retrans = ti.tcpi_total_retrans;
                s.rttUs = ti.tcpi_rtt;
                s.bytesAcked = ti.tcpi_bytes_acked;
                s.bytesReceived = ti.tcpi_bytes_received;
            }
            out.push_back(s);
        },
        error);
}

} // namespace

bool dumpSockets(QList<Socket> &out, QString *error) {
    NlSocket nl(NETLINK_SOCK_DIAG);
    if (nl.fd() < 0) {
        if (error)
            *error = errnoText("sock_diag socket");
        return false;
    }
    for (int family : {AF_INET, AF_INET6})
        for (int proto : {IPPROTO_TCP, IPPROTO_UDP})
            if (!dumpFamily(nl.fd(), family, proto, out, error))
                return false;
    return true;
}

bool dumpRouteRules(QList<RouteRule> &out, QString *error) {
    NlSocket nl(NETLINK_ROUTE);
    if (nl.fd() < 0) {
        if (error)
            *error = errnoText("rtnetlink socket");
        return false;
    }
    for (int family : {AF_INET, AF_INET6}) {
        struct {
            nlmsghdr nlh;
            fib_rule_hdr frh;
        } req{};
        req.nlh.nlmsg_len = sizeof req;
        req.nlh.nlmsg_type = RTM_GETRULE;
        req.nlh.nlmsg_flags = NLM_F_REQUEST | NLM_F_DUMP;
        req.frh.family = static_cast<__u8>(family);
        bool ok = dumpRequest(
            nl.fd(), &req, sizeof req,
            [&](const nlmsghdr *h) {
                if (h->nlmsg_type != RTM_NEWRULE)
                    return;
                auto *f = static_cast<const fib_rule_hdr *>(NLMSG_DATA(h));
                RouteRule r;
                r.table = f->table;
                r.action = f->action;
                r.invert = f->flags & FIB_RULE_INVERT;
                int alen = static_cast<int>(h->nlmsg_len - NLMSG_LENGTH(sizeof(*f)));
                for (auto *a = reinterpret_cast<const rtattr *>(f + 1); RTA_OK(a, alen); a = RTA_NEXT(a, alen)) {
                    const void *d = RTA_DATA(a);
                    switch (a->rta_type) {
                    case FRA_PRIORITY: r.priority = *static_cast<const quint32 *>(d); break;
                    case FRA_TABLE: r.table = *static_cast<const quint32 *>(d); break;
                    case FRA_FWMARK: r.fwmark = *static_cast<const quint32 *>(d); break;
                    case FRA_FWMASK: r.fwmask = *static_cast<const quint32 *>(d); break;
                    case FRA_IIFNAME: r.iif = QString::fromLocal8Bit(static_cast<const char *>(d)); break;
                    default: break;
                    }
                }
                out.push_back(r);
            },
            error);
        if (!ok)
            return false;
    }
    return true;
}

QList<DefaultRoute> dumpDefaultRoutes() {
    QList<DefaultRoute> out;
    NlSocket nl(NETLINK_ROUTE);
    if (nl.fd() < 0)
        return out;
    for (int family : {AF_INET, AF_INET6}) {
        struct {
            nlmsghdr nlh;
            rtmsg rtm;
        } req{};
        req.nlh.nlmsg_len = sizeof req;
        req.nlh.nlmsg_type = RTM_GETROUTE;
        req.nlh.nlmsg_flags = NLM_F_REQUEST | NLM_F_DUMP;
        req.rtm.rtm_family = static_cast<__u8>(family);
        dumpRequest(
            nl.fd(), &req, sizeof req,
            [&](const nlmsghdr *h) {
                if (h->nlmsg_type != RTM_NEWROUTE)
                    return;
                auto *rt = static_cast<const rtmsg *>(NLMSG_DATA(h));
                if (rt->rtm_dst_len != 0)
                    return;
                DefaultRoute d;
                d.family = family == AF_INET ? 4 : 6;
                d.table = rt->rtm_table;
                int alen = static_cast<int>(RTM_PAYLOAD(h));
                for (auto *a = RTM_RTA(rt); RTA_OK(a, alen); a = RTA_NEXT(a, alen)) {
                    const void *v = RTA_DATA(a);
                    switch (a->rta_type) {
                    case RTA_TABLE: d.table = *static_cast<const quint32 *>(v); break;
                    case RTA_OIF: d.ifindex = *static_cast<const int *>(v); break;
                    case RTA_PRIORITY: d.metric = *static_cast<const quint32 *>(v); break;
                    case RTA_GATEWAY: {
                        char buf[INET6_ADDRSTRLEN] = {};
                        if (inet_ntop(family, v, buf, sizeof buf))
                            d.gateway = QString::fromLatin1(buf);
                        break;
                    }
                    default: break;
                    }
                }
                out.push_back(d);
            },
            nullptr);
    }
    return out;
}

QList<quint32> defaultRouteTablesVia(int ifindex) {
    QList<quint32> tables;
    if (ifindex <= 0)
        return tables;
    for (const DefaultRoute &d : dumpDefaultRoutes())
        if (d.ifindex == ifindex && !tables.contains(d.table))
            tables.push_back(d.table);
    return tables;
}

} // namespace hx::netchain
