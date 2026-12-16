// Socket inode -> pid from /proc/*/fd, kept between refreshes.
#pragma once

#include "types.h"

#include <QSet>

namespace hx::netchain {

class ProcMap {
public:
    explicit ProcMap(QString procRoot = QStringLiteral("/proc"));

    // Updates the map so every inode in `wanted` resolves if its owner is readable.
    // New pids are scanned once; known pids are rescanned only while some wanted
    // inode is missing. Inodes that stay unreadable (other users' processes) are not
    // chased again for a while, so a steady state costs one readdir of /proc.
    void refresh(const QSet<quint64> &wanted);

    int pidOf(quint64 inode) const { return inodePid_.value(inode, 0); }

    // comm, exe, cmdline, ppid, uid, parent name and held TUN devices; no CPU bookkeeping.
    Proc identity(int pid) const;

    // comm, exe, cmdline, rss and CPU since the previous call for this pid.
    Proc proc(int pid, double intervalS);

    QList<int> pids() const { return entries_.keys(); }
    // Pids holding a /dev/net/tun fd (only those whose fds are readable).
    QList<int> tunHolders() const;
    int scansLastRefresh() const { return scans_; }

private:
    struct Entry {
        QList<quint64> inodes;
        QList<int> tunFds;
        int scannedTick = -1;
        quint64 cpuTicks = 0;
        bool haveCpu = false;
        Proc id;
        bool haveId = false;
        int idTick = -1;
    };
    bool scanPid(int pid, Entry &e);

    QString root_;
    QHash<int, Entry> entries_;
    QHash<quint64, int> inodePid_;
    QHash<quint64, int> unreadable_; // inode -> tick it was given up on
    int tick_ = 0;
    int scans_ = 0;
};

} // namespace hx::netchain
