// What 总览 and the sidebar judge from the live values: levels per page and thread, findings, the mascot mood
#include <QDateTime>
#include <algorithm>

#include "Hx.h"
#include "core/health.h"

namespace {

QString q(const std::string &s) { return QString::fromStdString(s); }
QString q(std::string_view s) { return QString::fromUtf8(s.data(), qsizetype(s.size())); }
qint64 nowMs() { return QDateTime::currentMSecsSinceEpoch(); }

} // namespace

QString Hx::level(const QString &metric, double value) const {
    auto m = hx::health::metric(metric.toStdString());
    return m ? q(hx::health::key(hx::health::classify(*m, value))) : QStringLiteral("normal");
}

QVariantMap Hx::threshold(const QString &metric) const {
    auto m = hx::health::metric(metric.toStdString());
    if (!m)
        return {};
    const auto &t = hx::health::threshold(*m);
    return {{"elevated", t.elevated}, {"high", t.high}, {"critical", t.critical}};
}

void Hx::buildHealth() {
    const auto &d = devices_;
    double recent = 0;
    if (auto it = hist_.find("cpu"); it != hist_.end() && !it->second.empty()) {
        auto n = std::min<std::size_t>(10, it->second.size());
        for (std::size_t i = it->second.size() - n; i < it->second.size(); ++i)
            recent += it->second[i];
        recent /= double(n) * 100.0;
    }
    auto report = hx::health::assess(d, recent);
    QVariantMap status;
    for (const auto &[page, l] : report.pages)
        status[q(page)] = q(hx::health::key(l));
    QVariantList findings;
    for (const auto &f : report.findings)
        findings.push_back(QVariantMap{{"level", q(hx::health::key(f.level))},
                                       {"page", q(f.page)},
                                       {"title", q(f.title)},
                                       {"why", q(f.why)}});
    dev_["status"] = status;
    dev_["findings"] = findings;
    dev_["cpuRecent"] = recent;
    if (d.cpu) {
        QVariantList levels;
        for (double t : d.cpu->threads)
            levels.push_back(int(hx::health::classify(hx::health::Metric::CoreBusy, t)));
        auto cpu = dev_["cpu"].toMap();
        cpu["levels"] = levels;
        dev_["cpu"] = cpu;
    }
}

void Hx::updateMood() {
    auto now = nowMs();
    const auto &d = devices_;
    auto held = [&](bool cond, qint64 &since) {
        since = cond ? (since ? since : now) : 0;
        return since && now - since >= 10000;
    };
    bool busy = held((d.cpu && d.cpu->total > 0.8) || peakLast("gpu") > 80, busySince_);
    double hot = std::max(d.cpu && d.cpu->temp ? *d.cpu->temp - 95 : -1.0, -1.0);
    for (const auto &g : d.gpus)
        if (g.temp)
            hot = std::max(hot, *g.temp - 90);
    bool overheating = held(hot >= 0, hotSince_);
    bool swapping = held(d.mem && d.mem->swapOutRate > 20e6, swapSince_);
    QString diskFull;
    if (d.fs)
        for (const auto &f : *d.fs)
            // nearly full: over 97 %, or a real system disk (not a small /boot) under 5 GB and over 90 %
            if (f.isSystem() && (f.usedFraction() > 0.97 ||
                                 (f.total > (16ull << 30) && f.avail < (5ull << 30) && f.usedFraction() > 0.9)))
                diskFull = q(f.mount);
    QString m, why;
    bool sustained = false;
    if (data_)
        for (const auto &p : data_->problems)
            sustained = sustained || p.kind == hx::problems::Kind::SustainedCpu;
    if (!d.cpu) {
        m = "sleepy";
        why = "还没有数据";
    } else if (awaySince_ && now - awaySince_ >= 60000) {
        m = "sleepy";
        why = "窗口在后台";
    } else if (now < flashUntil_) {
        m = flashMood_;
        why = flashWhy_;
    } else if (!diskFull.isEmpty()) {
        m = "concerned";
        why = diskFull + " 快满了";
    } else if (swapping) {
        m = "concerned";
        why = "内存不够, 正在大量换出到交换";
    } else if (overheating) {
        m = "concerned";
        why = "温度过高";
    } else if (sustained) {
        m = "alert";
        why = "有进程一直在吃 CPU";
    } else if (busy) {
        m = "busy";
        why = "负载很高";
    } else if (data_ && data_->problems.empty()) {
        m = "happy";
    } else {
        m = "calm";
    }
    if (m != mood_ || why != moodWhy_) {
        mood_ = m;
        moodWhy_ = why;
        emit moodChanged();
    }
}

double Hx::peakLast(const QString &key) const {
    auto it = hist_.find(key);
    return it == hist_.end() || it->second.empty() ? 0 : it->second.back();
}
