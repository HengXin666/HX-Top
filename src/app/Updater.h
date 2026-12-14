// The update dialogs' work: check GitHub on request or once a day at launch, download and verify the new
// AppImage, swap it in place and restart
#pragma once

#include <QObject>
#include <QtQml/qqmlregistration.h>
#include <atomic>

#include "core/update.h"

class Updater : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // idle, checking, latest, available, downloading, done, failed
    Q_PROPERTY(QString state READ state NOTIFY changed)
    Q_PROPERTY(QString current READ current CONSTANT)
    Q_PROPERTY(QString latest READ latest NOTIFY changed)
    Q_PROPERTY(QString asset READ asset NOTIFY changed)
    Q_PROPERTY(double size READ size NOTIFY changed)
    Q_PROPERTY(QString page READ page NOTIFY changed)
    Q_PROPERTY(double done READ done NOTIFY progressChanged)
    Q_PROPERTY(double secondsLeft READ secondsLeft NOTIFY progressChanged)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(QString managedBy READ managedBy CONSTANT)
    Q_PROPERTY(bool autoCheck READ autoCheck WRITE setAutoCheck NOTIFY changed)

public:
    explicit Updater(QObject *parent = nullptr);
    QString state() const { return state_; }
    QString current() const;
    QString latest() const { return QString::fromStdString(release_.version); }
    QString asset() const { return QString::fromStdString(release_.asset); }
    double size() const { return double(release_.size); }
    QString page() const { return QString::fromStdString(release_.page); }
    double done() const { return done_; }
    double secondsLeft() const { return secondsLeft_; }
    QString error() const { return error_; }
    QString managedBy() const;
    bool autoCheck() const { return autoCheck_; }
    void setAutoCheck(bool on);

    // silent: the launch check, which only speaks up when there is something new
    Q_INVOKABLE void check(bool silent = false);
    // the daily launch check, when it is on and due
    Q_INVOKABLE void launchCheck();
    Q_INVOKABLE void download();
    Q_INVOKABLE void restart();
    Q_INVOKABLE void dismiss();

signals:
    void changed();
    void progressChanged();
    // a dialog should open (a found update, or the result of a check the user asked for)
    void wantsDialog();

private:
    void setState(const QString &s);
    QString state_ = "idle", error_;
    hx::update::Release release_;
    hx::update::Install install_;
    double done_ = 0, secondsLeft_ = -1;
    bool autoCheck_ = true;
    std::atomic<bool> busy_{false};
};
