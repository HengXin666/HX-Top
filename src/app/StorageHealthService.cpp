#include "StorageHealthService.h"
#include "core/storage_health/storage_health.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QMetaObject>
#include <QPointer>
#include <thread>

namespace hx::storage_health {

StorageHealthService::StorageHealthService(QObject *parent) : QObject(parent) {}

static QVariantList toList(const QList<DriveHealth> &ds) {
    QVariantList l;
    for (const auto &d : ds)
        l << toVariant(d);
    return l;
}

void StorageHealthService::refresh(bool fresh) {
    if (m_busy)
        return;
    m_busy = true;
    emit changed();
    QPointer<StorageHealthService> self(this);
    std::thread([self, fresh] {
        const auto r = collectUdisks(fresh);
        const auto list = toList(r.drives);
        QMetaObject::invokeMethod(
            QCoreApplication::instance(),
            [self, list, e = r.error] {
                if (self)
                    self->finish(list, e, {});
            },
            Qt::QueuedConnection);
    }).detach();
}

void StorageHealthService::readWithSmartctl(const QString &device) {
    if (m_busy)
        return;
    m_busy = true;
    emit changed();
    QPointer<StorageHealthService> self(this);
    std::thread([self, device] {
        const auto r = collectSmartctl(device);
        const auto list = toList(r.drives);
        QMetaObject::invokeMethod(
            QCoreApplication::instance(),
            [self, list, e = r.error, device] {
                if (self)
                    self->finish(list, e, device);
            },
            Qt::QueuedConnection);
    }).detach();
}

void StorageHealthService::finish(const QVariantList &drives, const QString &error, const QString &replaceDevice) {
    m_busy = false;
    m_error = error;
    if (replaceDevice.isEmpty()) {
        m_drives = drives;
    } else if (!drives.isEmpty()) {
        bool replaced = false;
        for (auto &v : m_drives)
            if (v.toMap().value("device").toString() == replaceDevice) {
                v = drives.first();
                replaced = true;
            }
        if (!replaced)
            m_drives << drives.first();
    }
    m_updated = QDateTime::currentDateTime().toString("HH:mm:ss");
    emit changed();
}

} // namespace hx::storage_health
