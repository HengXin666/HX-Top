#include "core/talkers.h"

#include <QFileInfo>
#include <QSet>
#include <algorithm>

#include "core/netchain/netlink.h"
#include "core/netchain/procmap.h"

namespace hx::talkers {

std::vector<Talker> rates(const std::vector<SocketBytes> &now, Counters &prev, double secs) {
    std::map<std::string, Talker> by;
    Counters next;
    for (const auto &s : now) {
        next[s.inode] = {s.sent, s.recv};
        auto it = prev.find(s.inode);
        if (it == prev.end() || secs <= 0)
            continue;
        auto &t = by[s.name];
        t.name = s.name;
        t.tx += double(s.sent >= it->second.first ? s.sent - it->second.first : 0) / secs;
        t.rx += double(s.recv >= it->second.second ? s.recv - it->second.second : 0) / secs;
    }
    prev = std::move(next);
    std::vector<Talker> out;
    for (auto &[_, t] : by)
        if (t.rx + t.tx >= 1)
            out.push_back(std::move(t));
    std::stable_sort(out.begin(), out.end(), [](const Talker &a, const Talker &b) { return a.rx + a.tx > b.rx + b.tx; });
    return out;
}

Sampler::Sampler() : map_(std::make_unique<netchain::ProcMap>()) {}

Sampler::~Sampler() = default;

std::vector<Talker> Sampler::sample() {
    QList<netchain::Socket> sockets;
    netchain::dumpSockets(sockets);
    QSet<quint64> wanted;
    for (const auto &s : sockets)
        if (s.proto == netchain::Proto::Tcp && s.inode)
            wanted.insert(s.inode);
    map_->refresh(wanted);
    std::map<int, std::string> names;
    std::vector<SocketBytes> now;
    for (const auto &s : sockets) {
        if (s.proto != netchain::Proto::Tcp || !s.inode)
            continue;
        int pid = map_->pidOf(s.inode);
        if (pid <= 0)
            continue;
        auto [it, fresh] = names.try_emplace(pid);
        if (fresh) {
            auto p = map_->identity(pid);
            it->second = (p.comm.isEmpty() ? QFileInfo(p.exe).fileName() : p.comm).toStdString();
        }
        now.push_back({s.inode, it->second, s.bytesAcked, s.bytesReceived});
    }
    double secs = clock_.isValid() ? double(clock_.restart()) / 1000.0 : 0;
    if (!clock_.isValid())
        clock_.start();
    return rates(now, prev_, secs);
}

} // namespace hx::talkers
