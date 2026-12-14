#include "core/storage_health/storage_health.h"

#include <QTest>

using namespace hx::storage_health;

class StorageHealthTest : public QObject {
    Q_OBJECT
    static QVariantMap realNvme() { // UDisks2 SmartGetAttributes of a healthy SK hynix drive
        return {{"avail_spare", 100},
                {"spare_thresh", 10},
                {"percent_used", 1},
                {"total_data_read", quint64(38639995904000)},
                {"total_data_written", quint64(35712515072000)},
                {"power_cycles", 2525},
                {"unsafe_shutdowns", 129},
                {"media_errors", 0},
                {"num_err_log_entries", 0},
                {"wctemp", 359},
                {"cctemp", 360},
                {"warning_temp_time", 0u},
                {"critical_temp_time", 0u}};
    }
private slots:
    void healthyNvmeIsGood() {
        DriveHealth d;
        applyNvmeAttributes(d, realNvme());
        d.temperatureC = 57;
        assess(d);
        QCOMPARE(d.verdict, Verdict::Good);
        QCOMPARE(*d.bytesWritten, quint64(35712515072000));
        QCOMPARE(formatBytesDecimal(*d.bytesWritten), QStringLiteral("35.71 TB"));
        QVERIFY(qAbs(*d.warnTempC - 85.85) < 0.01);
        bool unsafeLine = false;
        for (const auto &r : d.reasons)
            unsafeLine |= r.text.contains("异常断电 129 次");
        QVERIFY(unsafeLine);
    }
    void spareAtThresholdIsBad() {
        auto a = realNvme();
        a["avail_spare"] = 10;
        DriveHealth d;
        applyNvmeAttributes(d, a);
        assess(d);
        QCOMPARE(d.verdict, Verdict::Bad);
    }
    void wearAndMediaErrorsAreCaution() {
        auto a = realNvme();
        a["percent_used"] = 93;
        a["media_errors"] = 4;
        DriveHealth d;
        applyNvmeAttributes(d, a);
        assess(d);
        QCOMPARE(d.verdict, Verdict::Caution);
        QCOMPARE(d.reasons.size() >= 2, true);
    }
    void criticalWarningBits() {
        DriveHealth d;
        applyNvmeAttributes(d, realNvme());
        applyNvmeCriticalWarning(d, {"temperature"});
        assess(d);
        QCOMPARE(d.verdict, Verdict::Caution);
        applyNvmeCriticalWarning(d, {"readonly"});
        assess(d);
        QCOMPARE(d.verdict, Verdict::Bad);
    }
    void hotDriveIsCaution() {
        DriveHealth d;
        applyNvmeAttributes(d, realNvme());
        d.temperatureC = 86;
        assess(d);
        QCOMPARE(d.verdict, Verdict::Caution);
        d.temperatureC = 88;
        assess(d);
        QCOMPARE(d.verdict, Verdict::Bad);
    }
    void sataCounters() {
        DriveHealth d;
        applyAtaAttributes(d, {{5, "reallocated-sector-count", 100, 100, 10, 8},
                               {199, "udma-crc-error-count", 200, 200, 0, 3},
                               {9, "power-on-hours", 90, 90, 0, 12000}});
        assess(d);
        QCOMPARE(d.verdict, Verdict::Caution);
        QCOMPARE(*d.reallocated, 8);
        QCOMPARE(*d.powerOnHours, quint64(12000));
        DriveHealth f;
        applyAtaAttributes(f, {{5, "reallocated-sector-count", 5, 5, 10, 2000}});
        assess(f);
        QCOMPARE(f.verdict, Verdict::Bad);
    }
    void smartctlNvmeJson() {
        const QByteArray j = R"({"device":{"name":"/dev/nvme0"},"model_name":"Predator SSD GM7 M.2 2TB",
          "serial_number":"PSBH53380719837","firmware_version":"4B2Q","nvme_total_capacity":2048408248320,
          "nvme_smart_health_information_log":{"critical_warning":4,"temperature":44,"available_spare":100,
          "available_spare_threshold":10,"percentage_used":2,"data_units_read":1000,"data_units_written":2000,
          "power_cycles":10,"power_on_hours":7889,"unsafe_shutdowns":3,"media_errors":0,"num_err_log_entries":5}})";
        DriveHealth d;
        QVERIFY(applySmartctlJson(d, j));
        assess(d);
        QCOMPARE(d.criticalWarnings, QStringList{"degraded"});
        QCOMPARE(d.verdict, Verdict::Bad);
        QCOMPARE(*d.bytesWritten, quint64(2000) * 512000);
        QCOMPARE(maskSerial(d.serial), QStringLiteral("PS***********37"));
        QVERIFY(toJsonString(d).find("5338") == std::string::npos);
    }
    void noSmartIsUnknown() {
        DriveHealth d;
        assess(d);
        QCOMPARE(d.verdict, Verdict::Unknown);
    }
};

QTEST_GUILESS_MAIN(StorageHealthTest)
#include "tst_storage_health.moc"
