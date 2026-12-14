// Interface rx/tx from /sys/class/net, with rates between calls.
#pragma once

#include "types.h"

#include <QElapsedTimer>

namespace hx::netchain {

class NicSampler {
public:
    QList<Nic> sample();

private:
    QHash<QString, QPair<quint64, quint64>> prev_;
    QElapsedTimer clock_;
};

} // namespace hx::netchain
