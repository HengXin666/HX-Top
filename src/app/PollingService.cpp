#include "PollingService.h"

#include <exception>
#include <pthread.h>

PollingService::PollingService(QObject *parent) : QObject(parent) {}

PollingService::~PollingService() { stopWorker(); }

void PollingService::stopWorker() {
    if (worker_.joinable()) {
        worker_.request_stop();
        cv_.notify_all();
        worker_.join();
    }
}

void PollingService::setActive(bool on) {
    if (on == active_)
        return;
    active_ = on;
    {
        std::lock_guard lk(mu_);
        runActive_ = on;
        wake_ = on;
    }
    if (on && !worker_.joinable())
        worker_ = std::jthread([this](std::stop_token st) { loop(st); });
    cv_.notify_all();
    emit activeChanged();
}

void PollingService::setIntervalMs(int ms) {
    if (ms == interval_)
        return;
    interval_ = ms;
    {
        std::lock_guard lk(mu_);
        runInterval_ = ms;
    }
    cv_.notify_all();
    emit intervalMsChanged();
}

void PollingService::refresh() {
    {
        std::lock_guard lk(mu_);
        wake_ = true;
    }
    if (!worker_.joinable())
        worker_ = std::jthread([this](std::stop_token st) { loop(st); });
    cv_.notify_all();
}

void PollingService::loop(std::stop_token st) {
    // a named thread so per-thread CPU (top -H, /proc/<pid>/task) says which service costs what
    pthread_setname_np(pthread_self(), QByteArray(metaObject()->className()).left(15).constData());
    while (!st.stop_requested()) {
        {
            std::unique_lock lk(mu_);
            auto ready = [&] { return wake_; };
            if (runActive_ && runInterval_ > 0)
                cv_.wait_for(lk, st, std::chrono::milliseconds(runInterval_), ready);
            else
                cv_.wait(lk, st, ready);
            if (st.stop_requested())
                return;
            if (!wake_ && !runActive_)
                continue;
            wake_ = false;
        }
        QMetaObject::invokeMethod(this, [this] {
            busy_ = true;
            emit busyChanged();
        });
        QVariant v;
        QString err;
        try {
            v = gather();
        } catch (const std::exception &e) {
            err = QString::fromUtf8(e.what());
        }
        QMetaObject::invokeMethod(this, [this, v = std::move(v), err = std::move(err)] { deliver(v, err); });
    }
}

void PollingService::deliver(QVariant v, QString err) {
    if (err.isEmpty())
        data_ = std::move(v);
    error_ = std::move(err);
    busy_ = false;
    emit dataChanged();
    emit busyChanged();
}
