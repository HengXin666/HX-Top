#include <QTest>

#include "core/cli.h"
#include "core/format.h"
#include "core/json.h"
#include "core/machine.h"

class TstCore : public QObject {
    Q_OBJECT
private slots:
    void numbersMatchSerde() {
        using hx::json::number;
        QCOMPARE(number(0.0), "0.0");
        QCOMPARE(number(1.0), "1.0");
        QCOMPARE(number(12.5), "12.5");
        QCOMPARE(number(0.1), "0.1");
        QCOMPARE(number(100.0 / 3), "33.333333333333336");
        QCOMPARE(number(0.0001), "0.0001");
        QCOMPARE(number(0.00001), "0.00001");
        QCOMPARE(number(0.000001), "1e-6");
        QCOMPARE(number(1.5e-7), "1.5e-7");
        QCOMPARE(number(1e16), "1e16");
        QCOMPARE(number(1234567890123456.0), "1234567890123456.0");
        QCOMPARE(number(-2.5), "-2.5");
        QCOMPARE(number(1.0 / 0.0), "null");
    }

    void writerKeepsOrderAndEscapes() {
        hx::json::Writer w;
        w.beginObject().field("b", 1).field("a", std::optional<int>{}).key("s").value("q\"\n\x01é");
        w.key("l").value(std::vector<int>{1, 2}).field("f", false).endObject();
        QCOMPARE(w.str(), "{\"b\":1,\"a\":null,\"s\":\"q\\\"\\n\\u0001é\",\"l\":[1,2],\"f\":false}");
    }

    void sizesAndDurationsReadNaturally() {
        using namespace hx::format;
        QCOMPARE(bytes(512), "512 B");
        QCOMPARE(bytes(3ull << 30), "3.0 GB");
        QCOMPARE(bytes(585ull << 20), "585 MB");
        QCOMPARE(duration(42.0), "42 秒");
        QCOMPARE(duration(3.0 * 3600.0 + 120.0), "3 小时 2 分");
        QCOMPARE(cores(120.0), "1.2 核");
        QCOMPARE(cores(4.0), "0.04 核");
        QCOMPARE(cores(0.1), "0 核");
        QCOMPARE(cores(1800.0), "18 核");
        QCOMPARE(hoursMin(2.09), "2 时 05 分");
        QCOMPARE(hoursMin(0.5), "30 分");
        QCOMPARE(lossy("a\xff"
                       "b"),
                 "a\xEF\xBF\xBD"
                 "b");
    }

    void machineNamesReadCleanly() {
        using namespace hx::machine;
        QCOMPARE(osName("NAME=\"Arch Linux\"\nPRETTY_NAME=\"Arch Linux\"\n").value(), "Arch Linux");
        QCOMPARE(cpuModel("processor\t: 0\nmodel name\t: 13th Gen Intel(R) Core(TM) i9-13980HX\n").value(),
                 "13th Gen Intel Core i9-13980HX");
        QCOMPARE(cpuModel("model name\t: AMD Ryzen 9 7950X 16-Core Processor\n").value(), "AMD Ryzen 9 7950X");
        QCOMPARE(cpuModel("model name\t: Intel(R) Core(TM) i7-8700 CPU @ 3.20GHz\n").value(), "Intel Core i7-8700");
    }

    void cliLeavesGuiArgumentsAlone() {
        char a0[] = "hx-top", a1[] = "--something";
        char *argv[] = {a0, a1};
        QVERIFY(!hx::cli::tryRun(2, argv).has_value());
        char j[] = "--json";
        char *argv2[] = {a0, j};
        QCOMPARE(hx::cli::tryRun(2, argv2).value(), 2);
    }
};

QTEST_GUILESS_MAIN(TstCore)
#include "tst_core.moc"
