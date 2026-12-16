#include "procmap.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>

#include <dirent.h>
#include <unistd.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>

namespace hx::netchain {
namespace {

constexpr int kUnreadableRetryTicks = 15;

QByteArray readSmall(const QString &path) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return {};
    return f.read(1 << 16);
}

QList<int> listPids(const QString &root) {
    QList<int> out;
    DIR *d = ::opendir(QFile::encodeName(root).constData());
    if (!d)
        return out;
    while (dirent *e = ::readdir(d)) {
        bool ok = false;
        int pid = QByteArray(e->d_name).toInt(&ok);
        if (ok && pid > 0)
            out.push_back(pid);
    }
    ::closedir(d);
    return out;
}

// Executable file name of a process; the command line's when exe is not readable (another user's).
QString exeName(const QString &root, int pid) {
    const QString base = QStringLiteral("%1/%2/").arg(root).arg(pid);
    QString exe = QFileInfo(base + QStringLiteral("exe")).symLinkTarget();
    if (exe.isEmpty())
        exe = QString::fromLocal8Bit(readSmall(base + QStringLiteral("cmdline")).split('\0').value(0));
    if (exe.isEmpty())
        exe = QString::fromLocal8Bit(readSmall(base + QStringLiteral("comm"))).trimmed();
    return QFileInfo(exe).fileName();
}

} // namespace

ProcMap::ProcMap(QString procRoot) : root_(std::move(procRoot)) {}

bool ProcMap::scanPid(int pid, Entry &e) {
    ++scans_;
    for (quint64 ino : std::as_const(e.inodes))
        if (inodePid_.value(ino) == pid)
            inodePid_.remove(ino);
    e.inodes.clear();
    e.tunFds.clear();
    e.scannedTick = tick_;
    const QByteArray dir = QFile::encodeName(QStringLiteral("%1/%2/fd").arg(root_).arg(pid));
    DIR *d = ::opendir(dir.constData());
    if (!d)
        return false;
    char target[64];
    while (dirent *ent = ::readdir(d)) {
        if (ent->d_name[0] == '.')
            continue;
        QByteArray link = dir + '/' + ent->d_name;
        ssize_t n = ::readlink(link.constData(), target, sizeof target - 1);
        if (n <= 8)
            continue;
        target[n] = 0;
        if (std::strcmp(target, "/dev/net/tun") == 0) {
            e.tunFds.push_back(QByteArray(ent->d_name).toInt());
            continue;
        }
        if (std::strncmp(target, "socket:[", 8) != 0)
            continue;
        quint64 ino = std::strtoull(target + 8, nullptr, 10);
        if (!ino)
            continue;
        e.inodes.push_back(ino);
        inodePid_.insert(ino, pid);
        unreadable_.remove(ino);
    }
    ::closedir(d);
    return true;
}

void ProcMap::refresh(const QSet<quint64> &wanted) {
    ++tick_;
    scans_ = 0;
    const QList<int> live = listPids(root_);
    QSet<int> liveSet(live.begin(), live.end());
    for (auto it = entries_.begin(); it != entries_.end();) {
        if (!liveSet.contains(it.key())) {
            for (quint64 ino : std::as_const(it->inodes))
                if (inodePid_.value(ino) == it.key())
                    inodePid_.remove(ino);
            it = entries_.erase(it);
        } else {
            ++it;
        }
    }
    for (int pid : live)
        if (!entries_.contains(pid))
            scanPid(pid, entries_[pid]);

    auto missing = [&] {
        QList<quint64> out;
        for (quint64 ino : wanted) {
            if (!ino || inodePid_.contains(ino))
                continue;
            auto u = unreadable_.constFind(ino);
            if (u != unreadable_.cend() && tick_ - *u < kUnreadableRetryTicks)
                continue;
            out.push_back(ino);
        }
        return out;
    };
    QList<quint64> miss = missing();
    if (!miss.isEmpty()) {
        // Stalest first: a socket opened since the last scan lives in a pid we know.
        QList<int> order = entries_.keys();
        std::sort(order.begin(), order.end(),
                  [&](int a, int b) { return entries_[a].scannedTick < entries_[b].scannedTick; });
        for (int pid : order) {
            Entry &e = entries_[pid];
            if (e.scannedTick == tick_)
                continue;
            scanPid(pid, e);
            bool done = std::all_of(miss.begin(), miss.end(), [&](quint64 i) { return inodePid_.contains(i); });
            if (done)
                break;
        }
        for (quint64 ino : missing())
            unreadable_.insert(ino, tick_);
    }
    for (auto it = unreadable_.begin(); it != unreadable_.end();)
        it = wanted.contains(it.key()) ? std::next(it) : unreadable_.erase(it);
}

Proc ProcMap::identity(int pid) const {
    Proc p;
    p.pid = pid;
    const QString base = QStringLiteral("%1/%2/").arg(root_).arg(pid);
    p.comm = QString::fromLocal8Bit(readSmall(base + QStringLiteral("comm"))).trimmed();
    p.exe = QFileInfo(base + QStringLiteral("exe")).symLinkTarget();
    for (const QByteArray &a : readSmall(base + QStringLiteral("cmdline")).split('\0'))
        if (!a.isEmpty())
            p.cmdline.push_back(QString::fromLocal8Bit(a));
    if (p.exe.isEmpty() && !p.cmdline.isEmpty())
        p.exe = p.cmdline.first();
    for (const QByteArray &line : readSmall(base + QStringLiteral("status")).split('\n')) {
        if (line.startsWith("PPid:"))
            p.ppid = line.mid(5).trimmed().toInt();
        else if (line.startsWith("Uid:"))
            p.uid = line.mid(4).simplified().split(' ').value(0).toUInt();
    }
    if (p.ppid > 1)
        p.parent = exeName(root_, p.ppid);
    auto it = entries_.constFind(pid);
    if (it != entries_.cend())
        for (int fd : it->tunFds) {
            // fdinfo of a TUN fd names its device: "iff:\ttun0"
            for (const QByteArray &line : readSmall(base + QStringLiteral("fdinfo/%1").arg(fd)).split('\n'))
                if (line.startsWith("iff:"))
                    p.tunIfs.push_back(QString::fromLocal8Bit(line.mid(4).trimmed()));
        }
    return p;
}

QList<int> ProcMap::tunHolders() const {
    QList<int> out;
    for (auto it = entries_.cbegin(); it != entries_.cend(); ++it)
        if (!it->tunFds.isEmpty())
            out.push_back(it.key());
    return out;
}

Proc ProcMap::proc(int pid, double intervalS) {
    Entry &cached = entries_[pid];
    // Identity does not change for a pid; TUN fds are re-read after each fd scan.
    if (!cached.haveId || cached.idTick != cached.scannedTick) {
        cached.id = identity(pid);
        cached.haveId = true;
        cached.idTick = cached.scannedTick;
    }
    Proc p = cached.id;
    const QString base = QStringLiteral("%1/%2/").arg(root_).arg(pid);
    const QByteArray stat = readSmall(base + QStringLiteral("stat"));
    int close = stat.lastIndexOf(')');
    if (close > 0) {
        const QList<QByteArray> f = stat.mid(close + 2).split(' ');
        // fields after "(comm) ": state=0 ... utime=11 stime=12 ... rss=21
        if (f.size() > 21) {
            quint64 ticks = f[11].toULongLong() + f[12].toULongLong();
            p.rssKb = f[21].toULongLong() * (::sysconf(_SC_PAGESIZE) / 1024);
            Entry &e = entries_[pid];
            if (e.haveCpu && intervalS > 0)
                p.cpuPct =
                    100.0 * double(ticks - std::min(ticks, e.cpuTicks)) / (intervalS * double(::sysconf(_SC_CLK_TCK)));
            e.cpuTicks = ticks;
            e.haveCpu = true;
        }
    }
    return p;
}

} // namespace hx::netchain
