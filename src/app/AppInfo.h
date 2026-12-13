// Static facts for the window chrome: version and what machine this is
#pragma once

#include <QObject>
#include <QString>
#include <QtQml/qqmlregistration.h>

class AppInfo : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(QString version READ version CONSTANT)
    Q_PROPERTY(QString host READ host CONSTANT)
    Q_PROPERTY(QString os READ os CONSTANT)
    Q_PROPERTY(QString cpu READ cpu CONSTANT)

public:
    explicit AppInfo(QObject *parent = nullptr);
    QString version() const;
    QString host() const { return host_; }
    QString os() const { return os_; }
    QString cpu() const { return cpu_; }

private:
    QString host_, os_, cpu_;
};
