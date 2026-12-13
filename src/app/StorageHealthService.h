// QML-facing wrapper: reads on demand in a worker thread, never polls.
#pragma once

#include <QObject>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>
#include <atomic>

namespace hx::storage_health {

class StorageHealthService : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QVariantList drives READ drives NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(QString updatedText READ updatedText NOTIFY changed)
public:
    explicit StorageHealthService(QObject *parent = nullptr);
    QVariantList drives() const { return m_drives; }
    bool busy() const { return m_busy; }
    QString error() const { return m_error; }
    QString updatedText() const { return m_updated; }

    Q_INVOKABLE void refresh(bool fresh = true);
    // pkexec smartctl for one device, replaces that drive's entry. Only from an explicit button.
    Q_INVOKABLE void readWithSmartctl(const QString &device);
signals:
    void changed();

private:
    void finish(const QVariantList &drives, const QString &error, const QString &replaceDevice);
    QVariantList m_drives;
    bool m_busy = false;
    QString m_error, m_updated;
};

} // namespace hx::storage_health
