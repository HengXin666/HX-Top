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
    Q_PROPERTY(QString uiFont READ uiFont CONSTANT)
    Q_PROPERTY(QString monoFont READ monoFont CONSTANT)

public:
    explicit AppInfo(QObject *parent = nullptr);
    QString version() const;
    QString host() const { return host_; }
    QString os() const { return os_; }
    QString cpu() const { return cpu_; }
    QString uiFont() const { return uiFont_; }
    QString monoFont() const { return monoFont_; }
    // HX_TOP_<name>_DEMO for headless screenshots, empty normally
    Q_INVOKABLE QString demo(const QString &name) const;

private:
    QString host_, os_, cpu_, uiFont_, monoFont_;
};
