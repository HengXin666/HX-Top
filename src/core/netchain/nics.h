// Interface rx/tx from /sys/class/net, with rates between calls.
#pragma once

#include "types.h"

#include <QDir>
#include <QElapsedTimer>

namespace hx::netchain {

// wifi | ethernet | tun | bridge | wireguard | virtual | loopback, from the device's sysfs directory.
QString ifaceKind(const QDir &dev, const QString &name);

class NicSampler {
public:
    QList<Nic> sample();

private:
    QHash<QString, QPair<quint64, quint64>> prev_;
    QElapsedTimer clock_;
};

} // namespace hx::netchain
