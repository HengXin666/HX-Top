// One refresh of the live machine into a Snapshot. Keeps the state that makes
// the next refresh cheap (inode map) and gives rates (bytes, CPU, resets).
#pragma once

#include "procmap.h"
#include "types.h"

#include <QElapsedTimer>

namespace hx::netchain {

class Sampler {
public:
    Sampler();
    Snapshot sample();
    QString lastError() const { return error_; }

private:
    void readRouting(Snapshot &s);
    ProcMap map_;
    QHash<quint64, quint64> prevBytes_;
    QHash<int, quint64> prevTotals_;
    QHash<int, QStringList> apiCandidates_; // pid -> controllers its command line or config names, once per pid
    SnmpDelta prevSnmp_;
    bool haveSnmp_ = false;
    QElapsedTimer clock_;
    qint64 prevMs_ = -1;
    QString error_;
};

SnmpDelta readTcpSnmp(const QString &path = QStringLiteral("/proc/net/snmp"));

} // namespace hx::netchain
