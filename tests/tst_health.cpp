#include <QTest>

#include "core/health.h"

using namespace hx::health;
using hx::devices::Devices;

namespace {

Devices calm() {
    Devices d;
    d.cpu.emplace();
    d.cpu->threads.assign(8, 0.1);
    d.cpu->temp = 50;
    d.mem.emplace();
    d.mem->total = 16ull << 30;
    d.mem->avail = 10ull << 30;
    return d;
}

bool has(const Report &r, const std::string &page, Level l) {
    for (const auto &f : r.findings)
        if (f.page == page && f.level == l)
            return true;
    return false;
}

} // namespace

class TstHealth : public QObject {
    Q_OBJECT
private slots:
    void levelsFollowTheTable() {
        QCOMPARE(classify(Metric::CpuTemp, 60), Level::Normal);
        QCOMPARE(classify(Metric::CpuTemp, 75), Level::Elevated);
        QCOMPARE(classify(Metric::CpuTemp, 91), Level::High);
        QCOMPARE(classify(Metric::CpuTemp, 99), Level::Critical);
        // smaller is worse for free memory
        QCOMPARE(classify(Metric::MemAvail, 0.5), Level::Normal);
        QCOMPARE(classify(Metric::MemAvail, 0.2), Level::Elevated);
        QCOMPARE(classify(Metric::MemAvail, 0.04), Level::Critical);
        // a pegged thread is high, never critical
        QCOMPARE(classify(Metric::CoreBusy, 1.0), Level::High);
        QCOMPARE(key(Level::Elevated), "elevated");
        QCOMPARE(metric("swapOut"), std::optional(Metric::SwapOut));
        QVERIFY(!metric("nope"));
    }

    void calmMachineHasNoFindings() {
        auto r = assess(calm(), 0.1);
        QVERIFY(r.findings.empty());
        QCOMPARE(r.pages.at("cpu"), Level::Normal);
        QCOMPARE(r.pages.at("network"), Level::Normal);
        QCOMPARE(r.pages.size(), std::size_t(7));
    }

    void findingsSayWhyWithValuesWorstFirst() {
        auto d = calm();
        d.cpu->temp = 92;
        d.mem->avail = 600ull << 20;
        auto r = assess(d, 0.9);
        QVERIFY(has(r, "memory", Level::Critical));
        QVERIFY(has(r, "cpu", Level::High));
        QCOMPARE(r.findings.front().level, Level::Critical);
        QCOMPARE(r.pages.at("memory"), Level::Critical);
        for (const auto &f : r.findings) {
            QVERIFY(!f.why.empty());
            QVERIFY2(f.why.find('%') == std::string::npos, f.why.c_str());
        }
        bool busy = false;
        for (const auto &f : r.findings)
            busy = busy || f.title == "处理器很忙: 7.2 / 8 核";
        QVERIFY(busy);
    }

    void elevatedMemoryIsListedElevatedCpuOnlyColours() {
        auto d = calm();
        d.mem->avail = 3ull << 30;
        auto r = assess(d, 0.6);
        QVERIFY(has(r, "memory", Level::Elevated));
        QCOMPARE(r.pages.at("cpu"), Level::Elevated);
        for (const auto &f : r.findings)
            QVERIFY(f.page != "cpu");
    }

    void bigDiskWithRoomOnlyHints() {
        auto d = calm();
        auto fs = std::make_shared<std::vector<hx::storage::Filesystem>>();
        hx::storage::Filesystem big;
        big.mount = "/data";
        big.total = 4000ull << 30;
        big.avail = 200ull << 30;
        hx::storage::Filesystem home;
        home.mount = "/home";
        home.total = 400ull << 30;
        home.avail = 30ull << 30;
        fs->push_back(big);
        fs->push_back(home);
        d.fs = fs;
        auto r = assess(d, 0.1);
        QCOMPARE(r.pages.at("storage"), Level::High);
        QCOMPARE(r.findings.size(), std::size_t(1));
        QCOMPARE(r.findings[0].title, "/home 只剩 30 GB");
    }

    void batteryOnlyWhileDischarging() {
        auto d = calm();
        hx::devices::BatSample b;
        b.charge = 0.1;
        b.energy = 5;
        b.energyFull = 50;
        b.power = 10;
        b.state = "充电中";
        b.charging = true;
        d.bats.push_back(b);
        QVERIFY(assess(d, 0.1).findings.empty());
        d.bats[0].state = "放电中";
        d.bats[0].charging = false;
        auto r = assess(d, 0.1);
        QVERIFY(has(r, "battery", Level::High));
        QCOMPARE(r.findings[0].title, "电量低: 剩 5.0 Wh, 约 30 分");
    }
};

QTEST_GUILESS_MAIN(TstHealth)
#include "tst_health.moc"
