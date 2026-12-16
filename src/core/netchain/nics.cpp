#include "nics.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QNetworkInterface>

#include <algorithm>

namespace hx::netchain {
namespace {

quint64 readNum(const QString &path) {
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll().trimmed().toULongLong() : 0;
}

QByteArray readText(const QString &path) {
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll().trimmed() : QByteArray();
}

} // namespace

QString ifaceKind(const QDir &dev, const QString &name) {
    Q_UNUSED(name);
    if (readText(dev.filePath(QStringLiteral("flags"))).toUInt(nullptr, 16) & 0x8) // IFF_LOOPBACK
        return QStringLiteral("loopback");
    if (QFile::exists(dev.filePath(QStringLiteral("tun_flags"))))
        return QStringLiteral("tun");
    if (readText(dev.filePath(QStringLiteral("uevent"))).contains("DEVTYPE=wireguard"))
        return QStringLiteral("wireguard");
    if (QFile::exists(dev.filePath(QStringLiteral("wireless"))) ||
        QFile::exists(dev.filePath(QStringLiteral("phy80211"))))
        return QStringLiteral("wifi");
    if (QFile::exists(dev.filePath(QStringLiteral("bridge"))))
        return QStringLiteral("bridge");
    if (QFileInfo(dev.filePath(QStringLiteral("device"))).exists())
        return QStringLiteral("ethernet");
    return QStringLiteral("virtual");
}

QList<Nic> NicSampler::sample() {
    const double dt = clock_.isValid() ? clock_.restart() / 1000.0 : (clock_.start(), 0.0);
    QList<Nic> out;
    const QDir net(QStringLiteral("/sys/class/net"));
    QHash<QString, QPair<quint64, quint64>> cur;
    QHash<QString, QStringList> addrs;
    for (const QNetworkInterface &i : QNetworkInterface::allInterfaces())
        for (const QNetworkAddressEntry &e : i.addressEntries())
            if (e.ip().protocol() == QAbstractSocket::IPv4Protocol)
                addrs[i.name()] << QStringLiteral("%1/%2").arg(e.ip().toString()).arg(e.prefixLength());
    for (const QString &name : net.entryList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::System)) {
        const QDir dev(net.filePath(name));
        Nic n;
        n.name = name;
        n.kind = ifaceKind(dev, name);
        QFile flags(dev.filePath(QStringLiteral("flags")));
        if (flags.open(QIODevice::ReadOnly))
            n.up = flags.readAll().trimmed().toUInt(nullptr, 16) & 0x1;
        n.ifindex = int(readNum(dev.filePath(QStringLiteral("ifindex"))));
        n.carrier = readText(dev.filePath(QStringLiteral("carrier"))) == "1";
        n.operstate = QString::fromLatin1(readText(dev.filePath(QStringLiteral("operstate"))));
        n.master = QFileInfo(dev.filePath(QStringLiteral("master"))).symLinkTarget().section(u'/', -1);
        if (n.kind == QLatin1String("bridge"))
            n.ports = int(QDir(dev.filePath(QStringLiteral("brif")))
                              .entryList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::System)
                              .size());
        n.addrs = addrs.value(name);
        n.rxBytes = readNum(dev.filePath(QStringLiteral("statistics/rx_bytes")));
        n.txBytes = readNum(dev.filePath(QStringLiteral("statistics/tx_bytes")));
        cur.insert(name, {n.rxBytes, n.txBytes});
        auto it = prev_.constFind(name);
        if (dt > 0 && it != prev_.cend()) {
            n.rxBps = double(n.rxBytes - std::min(n.rxBytes, it->first)) / dt;
            n.txBps = double(n.txBytes - std::min(n.txBytes, it->second)) / dt;
        }
        out.push_back(n);
    }
    prev_ = std::move(cur);
    // Real links first, then by traffic.
    auto rank = [](const Nic &n) {
        return n.kind == QLatin1String("wifi") || n.kind == QLatin1String("ethernet") ? 0
               : n.kind == QLatin1String("tun")                                       ? 1
                                                                                      : 2;
    };
    std::stable_sort(out.begin(), out.end(), [&](const Nic &a, const Nic &b) {
        if (rank(a) != rank(b))
            return rank(a) < rank(b);
        return a.rxBytes + a.txBytes > b.rxBytes + b.txBytes;
    });
    return out;
}

} // namespace hx::netchain
