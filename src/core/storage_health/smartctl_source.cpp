// Explicit fallback: pkexec smartctl -j -a <dev>. Shows a polkit prompt, so it runs only from a button.
#include "core/storage_health/storage_health.h"

#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>

namespace hx::storage_health {

CollectResult collectSmartctl(const QString &device) {
    CollectResult res;
    static const QRegularExpression ok(QStringLiteral("^/dev/(nvme\\d+(n\\d+)?|sd[a-z]+|hd[a-z]+)$"));
    if (!ok.match(device).hasMatch()) {
        res.error = QStringLiteral("不是可识别的整盘设备: %1").arg(device);
        return res;
    }
    const QString pkexec = QStandardPaths::findExecutable("pkexec");
    const QString smartctl = QStandardPaths::findExecutable("smartctl", {"/usr/sbin", "/usr/bin", "/sbin"});
    if (pkexec.isEmpty() || smartctl.isEmpty()) {
        res.error = QStringLiteral("没有找到 pkexec 或 smartctl (smartmontools)");
        return res;
    }
    QProcess p;
    p.start(pkexec, {smartctl, "-j", "-a", device});
    if (!p.waitForFinished(120000)) {
        p.kill();
        res.error = QStringLiteral("smartctl 超时");
        return res;
    }
    // smartctl uses bit flags in its exit code; JSON is still printed when bits >= 2 are set.
    if (p.exitCode() == 126 || p.exitCode() == 127) {
        res.error = QStringLiteral("授权被取消");
        return res;
    }
    DriveHealth d;
    d.objectPath = device;
    d.device = device;
    QString err;
    if (!applySmartctlJson(d, p.readAllStandardOutput(), &err)) {
        res.error = QStringLiteral("smartctl 输出无法解析: %1").arg(err);
        return res;
    }
    assess(d);
    res.drives.append(d);
    return res;
}

} // namespace hx::storage_health
