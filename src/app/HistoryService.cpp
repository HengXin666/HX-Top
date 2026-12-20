#include "HistoryService.h"

#include <QDateTime>
#include <algorithm>
#include <cmath>
#include <limits>

#include "core/history/timer.h"

namespace {

QString q(const std::string &s) {
    return QString::fromStdString(s);
}

QVariantMap toMap(const hx::history::Snapshot &s) {
    QVariantList top;
    for (const auto &p : s.top)
        top << QVariantMap{{"pid", p.pid},          {"ppid", p.ppid},  {"name", q(p.name)},
                           {"exe", q(p.exe)},       {"cmd", q(p.cmd)}, {"user", q(p.user)},
                           {"parent", q(p.parent)}, {"cpu", p.cpu},    {"rss", double(p.rss)}};
    return {{"t", qint64(s.t)},
            {"why", q(std::string(hx::history::key(s.why)))},
            {"by", q(s.by)},
            {"secs", s.secs},
            {"cpu", s.cpu},
            {"threads", s.threads},
            {"memUsed", double(s.memUsed)},
            {"memTotal", double(s.memTotal)},
            {"top", top}};
}

} // namespace

HistoryService::HistoryService(QObject *parent) : PollingService(parent) {
    setIntervalMs(30000);
}

HistoryService::~HistoryService() {
    stopWorker();
}

void HistoryService::setRangeSecs(int s) {
    if (s == range_)
        return;
    range_ = s;
    emit rangeSecsChanged();
    refresh();
}

void HistoryService::setTimer(bool on) {
    pendingTimer_ = on ? 1 : 0;
    refresh();
}

QVariantMap HistoryService::snapshot(qint64 t) const {
    std::lock_guard lk(mu_);
    auto best = std::min_element(snaps_.begin(), snaps_.end(), [&](const auto &a, const auto &b) {
        return std::llabs(a.t - t) < std::llabs(b.t - t);
    });
    return best == snaps_.end() ? QVariantMap{} : toMap(*best);
}

QVariant HistoryService::gather() {
    namespace h = hx::history;
    if (int p = pendingTimer_.exchange(-1); p >= 0) {
        p ? h::enableTimer(60) : h::disableTimer();
        timerDirty_ = true;
    }
    // systemctl only when the page opens or after a toggle, never on the 30 s reload
    if (timerDirty_.exchange(false)) {
        auto t = h::timerStatus();
        timer_ = {{"installed", t.installed}, {"active", t.active}, {"every", t.everySecs}};
    }
    const auto dir = h::dir();
    const qint64 now = QDateTime::currentSecsSinceEpoch(), range = range_.load();
    // about 60 to 240 slots whatever the range
    qint64 step = 60;
    for (qint64 s : {60, 120, 300, 600, 1800, 3600})
        if (s * 240 >= range) {
            step = s;
            break;
        }
    const qint64 start = (now - range) / step * step;
    const int n = int((now - start + step - 1) / step);
    std::vector<double> cpuAvg(n, 0), cpuMax(n, 0), memMax(n, 0), secs(n, 0);
    int threads = 0;
    double memTotal = 0;
    for (const auto &b : h::readBuckets(dir, start, now)) {
        const int i = std::clamp(int((b.t - start) / step), 0, n - 1);
        cpuAvg[i] += b.cpuAvg * b.secs;
        secs[i] += b.secs;
        cpuMax[i] = std::max(cpuMax[i], b.cpuMax);
        memMax[i] = std::max(memMax[i], b.memMax);
        threads = b.threads;
        memTotal = double(b.memTotal);
    }
    QVariantList times, avg, peak, mem, gaps;
    // a slot nobody recorded is NaN, which HX-UI-Qt's AreaChart draws as a break in the line, not as 0
    const double none = std::numeric_limits<double>::quiet_NaN();
    for (int i = 0; i < n; ++i) {
        const bool gap = secs[i] <= 0;
        times << double((start + (i + 1) * step) * 1000);
        avg << (gap ? none : cpuAvg[i] / secs[i]);
        peak << (gap ? none : cpuMax[i]);
        mem << (gap ? none : memMax[i]);
        gaps << gap;
    }
    auto snaps = h::readSnapshots(dir, start, now);
    QVariantList list;
    for (auto it = snaps.rbegin(); it != snaps.rend(); ++it) {
        const auto &s = *it;
        QVariantMap m{{"t", qint64(s.t)},
                      {"why", q(std::string(h::key(s.why)))},
                      {"cpu", s.cpu},
                      {"threads", s.threads},
                      {"slot", int((s.t - start) / step)}};
        if (!s.top.empty())
            m["lead"] = QVariantMap{{"name", q(s.top[0].name)}, {"cpu", s.top[0].cpu}};
        list << m;
    }
    {
        std::lock_guard lk(mu_);
        snaps_ = std::move(snaps);
    }
    return QVariantMap{{"start", start},       {"step", step},  {"times", times},  {"cpuAvg", avg},
                       {"cpuMax", peak},       {"mem", mem},    {"gaps", gaps},    {"threads", threads},
                       {"memTotal", memTotal}, {"snaps", list}, {"timer", timer_}, {"dir", q(dir.string())}};
}
