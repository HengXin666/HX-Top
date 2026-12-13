#include "AppInfo.h"

#include "core/machine.h"
#include "hx_version.h"

AppInfo::AppInfo(QObject *parent) : QObject(parent) {
    auto m = hx::machine::read();
    host_ = QString::fromStdString(m.host);
    os_ = QString::fromStdString(m.os);
    cpu_ = QString::fromStdString(m.cpu);
}

QString AppInfo::version() const {
    return QString::fromLatin1(hx::kVersion);
}
