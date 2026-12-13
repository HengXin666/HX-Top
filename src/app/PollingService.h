// Base for a QML service that gathers on its own thread while a page shows it:
// QML binds `active` to the page's visibility; while active, gather() runs every intervalMs on a worker thread
// and its result lands in `data` on the GUI thread. Inactive costs nothing but one sleeping thread.
#pragma once

#include <QObject>
#include <QVariant>
#include <condition_variable>
#include <mutex>
#include <thread>

class PollingService : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool active READ active WRITE setActive NOTIFY activeChanged)
    Q_PROPERTY(int intervalMs READ intervalMs WRITE setIntervalMs NOTIFY intervalMsChanged)
    Q_PROPERTY(QVariant data READ data NOTIFY dataChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(QString error READ error NOTIFY dataChanged)

public:
    explicit PollingService(QObject *parent = nullptr);
    ~PollingService() override;

    bool active() const { return active_; }
    void setActive(bool on);
    int intervalMs() const { return interval_; }
    void setIntervalMs(int ms);
    QVariant data() const { return data_; }
    bool busy() const { return busy_; }
    QString error() const { return error_; }

    // Gather once now (also when inactive), e.g. behind a refresh button
    Q_INVOKABLE void refresh();

signals:
    void activeChanged();
    void intervalMsChanged();
    void dataChanged();
    void busyChanged();

protected:
    // Runs on the worker thread: read only what you own, return plain QVariant data (maps, lists, numbers);
    // throw std::exception to report an error. intervalMs 0 means gather only on refresh()
    virtual QVariant gather() = 0;
    // Call from the subclass destructor so gather() never runs on a half-destroyed object
    void stopWorker();

private:
    void loop(std::stop_token st);
    void deliver(QVariant v, QString err);

    bool active_ = false;
    int interval_ = 2000;
    QVariant data_;
    bool busy_ = false;
    QString error_;

    std::mutex mu_;
    std::condition_variable_any cv_;
    bool wake_ = false;
    bool runActive_ = false;
    int runInterval_ = 2000;
    std::jthread worker_;
};
