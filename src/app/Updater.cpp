#include "Updater.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QPointer>
#include <QProcess>
#include <thread>

#include "hx_version.h"

Updater::Updater(QObject *parent) : QObject(parent), install_(hx::update::Install::detect()) {
    autoCheck_ = hx::update::State::load().autoCheck;
    // made-up releases for screenshots, never answered
    auto demo = qgetenv("HX_TOP_UPDATE_DEMO");
    if (!demo.isEmpty()) {
        release_ = {"v9.9.9", "9.9.9", "HX-Top-9.9.9-x86_64.AppImage", "", 31457280, "", "https://github.com/HengXin666/HX-Top/releases/tag/v9.9.9"};
        state_ = demo == "downloading" ? "downloading" : demo == "done" ? "done" : "available";
        done_ = demo == "downloading" ? 12582912 : 0;
        secondsLeft_ = 6;
    }
}

QString Updater::current() const { return QString::fromLatin1(hx::kVersion); }

QString Updater::managedBy() const { return QString::fromUtf8(install_.managedBy().data(), qsizetype(install_.managedBy().size())); }

void Updater::setAutoCheck(bool on) {
    if (on == autoCheck_)
        return;
    autoCheck_ = on;
    auto s = hx::update::State::load();
    s.autoCheck = on;
    s.save();
    emit changed();
}

void Updater::setState(const QString &s) {
    state_ = s;
    emit changed();
}

void Updater::launchCheck() {
    if (!qgetenv("HX_TOP_UPDATE_DEMO").isEmpty()) {
        emit wantsDialog();
        return;
    }
    auto s = hx::update::State::load();
    if (!s.due(hx::update::now()) || install_.kind != hx::update::Install::AppImage)
        return;
    s.last = hx::update::now();
    s.save();
    check(true);
}

void Updater::check(bool silent) {
    if (busy_.exchange(true))
        return;
    if (!silent) {
        setState("checking");
        emit wantsDialog();
    }
    QPointer<Updater> self(this);
    std::string current = hx::kVersion;
    std::thread([self, current, silent] {
        hx::update::Release rel;
        std::string err;
        bool newer = false;
        try {
            rel = hx::update::latest();
            newer = hx::update::isNewer(rel.version, current);
        } catch (const std::exception &e) {
            err = e.what();
        }
        QMetaObject::invokeMethod(qApp, [self, rel, err, newer, silent] {
            if (!self)
                return;
            self->busy_ = false;
            self->release_ = rel;
            self->error_ = QString::fromStdString(err);
            if (!err.empty())
                self->setState(silent ? "idle" : "failed");
            else
                self->setState(newer ? "available" : silent ? "idle" : "latest");
            if (newer && silent)
                emit self->wantsDialog();
        });
    }).detach();
}

void Updater::download() {
    if (install_.kind != hx::update::Install::AppImage) {
        error_ = managedBy();
        setState("failed");
        return;
    }
    if (busy_.exchange(true))
        return;
    setState("downloading");
    done_ = 0;
    QPointer<Updater> self(this);
    auto rel = release_;
    auto target = install_.path;
    std::thread([self, rel, target] {
        QElapsedTimer t;
        t.start();
        std::string err;
        try {
            hx::update::install(rel, target, [&](std::uint64_t done, std::uint64_t total) {
                double secs = t.elapsed() / 1000.0;
                double left = done > 0 && secs > 0.5 ? (double(total) - double(done)) / (double(done) / secs) : -1;
                QMetaObject::invokeMethod(qApp, [self, done, left] {
                    if (!self)
                        return;
                    self->done_ = double(done);
                    self->secondsLeft_ = left;
                    emit self->progressChanged();
                });
            });
        } catch (const std::exception &e) {
            err = e.what();
        }
        QMetaObject::invokeMethod(qApp, [self, err] {
            if (!self)
                return;
            self->busy_ = false;
            self->error_ = QString::fromStdString(err);
            self->setState(err.empty() ? "done" : "failed");
            emit self->wantsDialog();
        });
    }).detach();
}

void Updater::restart() {
    auto path = QString::fromStdString(install_.path);
    if (path.isEmpty() || !QProcess::startDetached(path, {})) {
        error_ = "重启失败";
        setState("failed");
        return;
    }
    QCoreApplication::quit();
}

void Updater::dismiss() {
    if (state_ != "downloading")
        setState(release_.version.empty() ? "idle" : state_ == "available" ? "available" : "idle");
}
