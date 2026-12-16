#include "core/talkers.h"

#include <QFileInfo>
#include <QSet>
#include <algorithm>
#include <unistd.h>

#include "core/netchain/netlink.h"
#include "core/netchain/procmap.h"

namespace hx::talkers {

std::vector<Talker> rates(const std::vector<SocketBytes> &now, Counters &prev, double secs) {
    std::map<std::string, Talker> by;
    Counters next;
    for (const auto &s : now) {
        next[s.inode] = {s.sent, s.recv};
        auto it = prev.find(s.inode);
        if (it == prev.end() || secs <= 0 || s.name.empty())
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
    std::stable_sort(out.begin(), out.end(),
                     [](const Talker &a, const Talker &b) { return a.rx + a.tx > b.rx + b.tx; });
    return out;
}

Sampler::Sampler() : map_(std::make_unique<netchain::ProcMap>()) {}

Sampler::~Sampler() = default;

std::vector<Talker> Sampler::sample() {
    QList<netchain::Socket> sockets;
    netchain::dumpSockets(sockets);
    // only a socket that moved bytes since the last sample can be a talker, and only one of our own user can be
    // traced through /proc/<pid>/fd; tracing any other rescans every process whenever a connection opens
    const quint32 me = ::getuid();
    QSet<quint64> moved;
    for (const auto &s : sockets) {
        if (s.proto != netchain::Proto::Tcp || !s.inode || (me != 0 && s.uid != me))
            continue;
        auto it = prev_.find(s.inode);
        if (it != prev_.end() && (it->second.first != s.bytesAcked || it->second.second != s.bytesReceived))
            moved.insert(s.inode);
    }
    map_->refresh(moved);
    std::map<int, std::string> names;
    std::vector<SocketBytes> now;
    for (const auto &s : sockets) {
        if (s.proto != netchain::Proto::Tcp || !s.inode)
            continue;
        std::string name;
        if (int pid = moved.contains(s.inode) ? map_->pidOf(s.inode) : 0; pid > 0) {
            auto [it, fresh] = names.try_emplace(pid);
            if (fresh) {
                auto p = map_->identity(pid);
                it->second = (p.comm.isEmpty() ? QFileInfo(p.exe).fileName() : p.comm).toStdString();
            }
            name = it->second;
        }
        now.push_back({s.inode, std::move(name), s.bytesAcked, s.bytesReceived});
    }
    double secs = clock_.isValid() ? double(clock_.restart()) / 1000.0 : 0;
    if (!clock_.isValid())
        clock_.start();
    return rates(now, prev_, secs);
}

} // namespace hx::talkers
