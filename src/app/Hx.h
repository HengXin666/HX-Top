// The live data every page reads: one gather thread produces a frame per tick (devices always, the process
// analysis when a page needs it); this object turns frames into QML values, keeps the chart history and the mood
#pragma once

#include <QObject>
#include <QTimer>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>
#include <condition_variable>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <thread>

#include "RowModel.h"
#include "core/devices/devices.h"
#include "core/problems.h"
#include "core/procs_model.h"

struct HxData {
    hx::Analysis analysis;
    std::vector<hx::problems::Problem> problems;
};

struct Frame {
    hx::devices::Devices dev;
    std::shared_ptr<const HxData> hx;
};

class Hx : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(QVariantMap dev READ dev NOTIFY tick)
    Q_PROPERTY(QVariantMap summary READ summary NOTIFY analysisChanged)
    Q_PROPERTY(bool hasAnalysis READ hasAnalysis NOTIFY analysisChanged)
    Q_PROPERTY(QVariantMap badges READ badges NOTIFY tick)
    Q_PROPERTY(QString mood READ mood NOTIFY moodChanged)
    Q_PROPERTY(QString moodWhy READ moodWhy NOTIFY moodChanged)
    Q_PROPERTY(double uptime READ uptime NOTIFY tick)
    Q_PROPERTY(bool wantProcesses READ wantProcesses WRITE setWantProcesses NOTIFY wantProcessesChanged)
    // 0 active, 1 in the background, 2 minimized or hidden
    Q_PROPERTY(int windowState READ windowState WRITE setWindowState NOTIFY windowStateChanged)
    Q_PROPERTY(RowModel *procRows READ procRows CONSTANT)
    Q_PROPERTY(RowModel *problemRows READ problemRows CONSTANT)
    Q_PROPERTY(RowModel *originRows READ originRows CONSTANT)
    Q_PROPERTY(RowModel *appRows READ appRows CONSTANT)
    Q_PROPERTY(QString procMode READ procMode WRITE setProcMode NOTIFY procViewChanged)
    Q_PROPERTY(QString procQuery READ procQuery WRITE setProcQuery NOTIFY procViewChanged)

public:
    explicit Hx(QObject *parent = nullptr);
    ~Hx() override;

    QVariantMap dev() const { return dev_; }
    QVariantMap summary() const { return summary_; }
    bool hasAnalysis() const { return bool(data_); }
    QVariantMap badges() const { return badges_; }
    QString mood() const { return mood_; }
    QString moodWhy() const { return moodWhy_; }
    double uptime() const;
    bool wantProcesses() const { return wantProcesses_; }
    void setWantProcesses(bool on);
    int windowState() const { return windowState_; }
    void setWindowState(int s);
    RowModel *procRows() { return &procRows_; }
    RowModel *problemRows() { return &problemRows_; }
    RowModel *originRows() { return &originRows_; }
    RowModel *appRows() { return &appRows_; }
    QString procMode() const { return procMode_; }
    void setProcMode(const QString &m);
    QString procQuery() const { return procQuery_; }
    void setProcQuery(const QString &q);

    Q_INVOKABLE QVariantList series(const QString &key) const;
    // the same history without a copy, for C++ charts (SeriesPlot); empty for an unknown key
    const std::deque<double> &history(const QString &key) const;
    // the time (ms since the epoch) of each history sample, oldest first, aligned with history() at the newest end
    const std::deque<qint64> &times() const { return times_; }
    // a history value in its unit: cpu as busy cores (and percent), mem/swap/vram as bytes, rates as bytes/s,
    // temperatures in °C, power in W, the rest in percent
    Q_INVOKABLE QString formatValue(const QString &key, double v) const;
    // what a chart's y axis counts for this key: the factor from the stored value and whether steps follow 1024
    struct Axis {
        double scale = 1;
        double base = 10;
        QString unit;
    };
    Axis axisFor(const QString &key) const;
    QString formatAxis(const QString &key, double display) const;
    Q_INVOKABLE double peak(const QString &key) const;
    Q_INVOKABLE double mean(const QString &key) const;
    // "normal", "elevated", "high" or "critical" for a value of a metric in core/health.h ("cpuTemp", "fsAvail")
    Q_INVOKABLE QString level(const QString &metric, double value) const;
    // that metric's limits: {elevated, high, critical}
    Q_INVOKABLE QVariantMap threshold(const QString &metric) const;
    Q_INVOKABLE void toggleGroup(const QString &key);
    Q_INVOKABLE void expandAll(const QString &key);
    Q_INVOKABLE QVariantMap process(int pid) const;
    // one problem explained for the detail sheet: why it was flagged, its processes and who started them; empty
    // once the problem is gone
    Q_INVOKABLE QVariantMap problemDetail(const QString &key) const;
    // which of these pids "end" would signal and why the others are left alone
    Q_INVOKABLE QVariantMap endPlan(const QVariantList &pids) const;
    Q_INVOKABLE QVariantList groupPids(const QString &groupId) const;
    Q_INVOKABLE void endPids(const QVariantList &pids);
    Q_INVOKABLE QVariantMap devicePage(const QString &id, int index) const;
    // a short-lived mood after an event (kill refused, update failed)
    Q_INVOKABLE void flash(const QString &mood, const QString &why, int secs);
    Q_INVOKABLE QString iconFor(const QStringList &hints);
    Q_INVOKABLE QString monogram(const QString &name, int letters) const;
    Q_INVOKABLE void copyText(const QString &text) const;
    Q_INVOKABLE void openFolder(const QString &path) const;

signals:
    void tick();
    void analysisChanged();
    void moodChanged();
    void wantProcessesChanged();
    void windowStateChanged();
    void procViewChanged();
    void toast(const QString &text);

private:
    void loop(std::stop_token st);
    void apply(std::shared_ptr<Frame> f);
    void push(const QString &key, double v);
    void buildDev();
    void buildHealth();
    void buildSummary();
    void buildProcRows();
    void buildOriginRows();
    void buildAppRows();
    void updateMood();
    QVariantMap row(const hx::procs::GroupModel &g) const;
    // the key a problem row and its detail sheet share
    static QString problemKey(const hx::problems::Problem &p, std::size_t i);
    double peakLast(const QString &key) const;

    friend QVariantMap devicePageFor(const Hx &hx, const QString &id, int index);

    hx::devices::Devices devices_;
    std::shared_ptr<const HxData> data_;
    QVariantMap dev_, summary_, badges_;
    std::map<QString, std::deque<double>> hist_;
    std::deque<qint64> times_;
    QString mood_ = "sleepy", moodWhy_;
    QString flashMood_, flashWhy_;
    qint64 flashUntil_ = 0;
    qint64 busySince_ = 0, hotSince_ = 0, swapSince_ = 0, awaySince_ = 0;
    bool wantProcesses_ = false;
    int windowState_ = 0;
    QString procMode_ = "origin", procQuery_;
    QSet<QString> expanded_, expandedAll_;
    QStringList procOrder_;
    qint64 procOrderAt_ = 0;
    QHash<QString, QString> icons_;
    RowModel procRows_, problemRows_, originRows_, appRows_;

    mutable std::mutex mu_;
    std::condition_variable_any cv_;
    bool go_ = false;
    std::atomic<bool> want_{false};
    std::atomic<int> state_{0};
    std::jthread worker_;
};
