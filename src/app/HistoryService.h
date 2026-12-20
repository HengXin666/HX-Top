// 历史 page: the recorded CPU/memory buckets binned for the chosen range, the snapshots in it, and the background
// timer's state; every 30 s while shown. snapshot(t) returns one recorded moment's top processes
#pragma once

#include "PollingService.h"

#include <QVariantMap>
#include <QtQml/qqmlregistration.h>
#include <atomic>
#include <mutex>
#include <vector>

#include "core/history/history.h"

class HistoryService : public PollingService {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(int rangeSecs READ rangeSecs WRITE setRangeSecs NOTIFY rangeSecsChanged)

public:
    explicit HistoryService(QObject *parent = nullptr);
    ~HistoryService() override;

    int rangeSecs() const { return range_; }
    void setRangeSecs(int s);
    // the recorded snapshot closest to t (unix seconds) within the loaded range: {t, why, by, secs, cpu, threads,
    // memUsed, memTotal, top: [{pid, ppid, name, exe, cmd, user, parent, cpu, rss}]}; empty when none
    Q_INVOKABLE QVariantMap snapshot(qint64 t) const;
    // turn the systemd user timer on or off (on the service thread), then reload
    Q_INVOKABLE void setTimer(bool on);

signals:
    void rangeSecsChanged();

protected:
    QVariant gather() override;

private:
    std::atomic<int> range_{3600};
    // -1 nothing, 0 disable, 1 enable
    std::atomic<int> pendingTimer_{-1};
    std::atomic<bool> timerDirty_{true};
    QVariantMap timer_;
    mutable std::mutex mu_;
    std::vector<hx::history::Snapshot> snaps_;
};
