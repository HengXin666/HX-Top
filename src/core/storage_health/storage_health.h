// Drive health from UDisks2 SMART data (no root), or smartctl JSON behind an explicit button.
// Pure parsing and the verdict live here so they can be tested without a bus or a drive.
#pragma once

#include <QList>
#include <QString>
#include <QStringList>
#include <QVariantMap>
#include <optional>

namespace hx::json {
class Writer;
}

namespace hx::storage_health {

enum class Verdict { Good, Caution, Bad, Unknown };

QString verdictText(Verdict v); // 良好 / 注意 / 危险 / 未知
QString verdictKey(Verdict v);  // good / caution / bad / unknown

struct AtaAttribute {
    int id = 0;
    QString name;
    int value = -1, worst = -1, threshold = -1;
    qint64 raw = 0;
};

struct Reason {
    Verdict level = Verdict::Good;
    QString text; // plain language, concrete value inside
};

struct DriveHealth {
    QString objectPath; // UDisks drive object, or /dev path for smartctl
    QString device;     // /dev/nvme0n1 when known
    QString kind;       // "nvme" | "ata" | "other"
    QString model, serial, firmware;
    quint64 sizeBytes = 0;
    bool smartSupported = false;
    QString source; // "udisks2" | "smartctl"

    std::optional<double> temperatureC, warnTempC, critTempC;
    QStringList criticalWarnings; // spare temperature degraded readonly volatile_mem pmr_readonly
    std::optional<int> percentUsed, availSpare, spareThreshold;
    std::optional<quint64> bytesRead, bytesWritten;
    std::optional<quint64> powerOnHours, powerCycles, unsafeShutdowns;
    std::optional<quint64> mediaErrors, errorLogEntries;
    std::optional<quint64> warnTempMinutes, critTempMinutes;

    // SATA
    bool ataFailing = false;
    QList<AtaAttribute> ataAttributes;
    std::optional<qint64> reallocated, pending, uncorrectable, crcErrors;

    QString selftestStatus;
    Verdict verdict = Verdict::Unknown;
    QList<Reason> reasons;
    QVariantMap raw; // everything the source returned, untouched
};

QString maskSerial(const QString &serial);
double kelvinToCelsius(double k);

// UDisks2 NVMe.Controller.SmartGetAttributes reply (bytes already, temperatures in K).
void applyNvmeAttributes(DriveHealth &d, const QVariantMap &attrs);
void applyNvmeCriticalWarning(DriveHealth &d, const QStringList &bits);
// UDisks2 Drive.Ata.SmartGetAttributes rows.
void applyAtaAttributes(DriveHealth &d, const QList<AtaAttribute> &rows);
// smartctl -j -a output.
bool applySmartctlJson(DriveHealth &d, const QByteArray &json, QString *error = nullptr);

// Fills verdict and reasons from whatever fields are known.
void assess(DriveHealth &d);

// CLI and UI share one schema; serial is always masked.
void writeJson(hx::json::Writer &w, const DriveHealth &d);
std::string toJsonString(const DriveHealth &d);

// One row per value for the UI: {key,label,value,raw,level}.
QVariantList displayRows(const DriveHealth &d);
QVariantMap toVariant(const DriveHealth &d);

QString formatBytesDecimal(quint64 bytes); // 35.71 TB, 953.9 GB

// Sources (udisks_source.cpp / smartctl_source.cpp).
struct CollectResult {
    QList<DriveHealth> drives;
    QString error;
};
// refresh=true asks each drive for a fresh SMART read first (SmartUpdate). On demand only.
CollectResult collectUdisks(bool refresh);
// pkexec smartctl -j -a <device>; asks for authorization, so only behind an explicit button.
CollectResult collectSmartctl(const QString &device);

} // namespace hx::storage_health
