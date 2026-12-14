#include "AppInfo.h"

#include <QFontDatabase>

#include "core/machine.h"
#include "hx_version.h"

AppInfo::AppInfo(QObject *parent) : QObject(parent) {
    auto m = hx::machine::read();
    host_ = QString::fromStdString(m.host);
    os_ = QString::fromStdString(m.os);
    cpu_ = QString::fromStdString(m.cpu);
    // our own fonts, not the desktop's (a monospace UI font would make Chinese text look like code)
    auto families = QFontDatabase::families();
    auto pick = [&](QStringList wanted, const char *fallback) {
        for (const auto &w : wanted)
            if (families.contains(w))
                return w;
        return QString::fromLatin1(fallback);
    };
    uiFont_ = pick({"Noto Sans CJK SC", "Source Han Sans SC", "思源黑体", "HarmonyOS Sans SC", "Microsoft YaHei",
                    "微软雅黑", "PingFang SC", "WenQuanYi Micro Hei", "Noto Sans"},
                   "sans-serif");
    monoFont_ = pick({"JetBrains Mono", "JetBrainsMono Nerd Font", "Cascadia Mono", "Fira Code", "Source Code Pro",
                      "Consolas", "DejaVu Sans Mono"},
                     "monospace");
}

QString AppInfo::demo(const QString &name) const {
    return QString::fromLocal8Bit(qgetenv(("HX_TOP_" + name.toUpper() + "_DEMO").toLatin1()));
}

QString AppInfo::version() const { return QString::fromLatin1(hx::kVersion); }
