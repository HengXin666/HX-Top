#include <QTest>

#include "core/talkers.h"

using namespace hx::talkers;

class TstTalkers : public QObject {
    Q_OBJECT
private slots:
    void ratesPerProgramBusiestFirst() {
        Counters prev;
        QVERIFY(rates({{1, "firefox", 100, 1000}, {2, "firefox", 0, 0}, {3, "git", 50, 50}}, prev, 1).empty());
        auto r = rates({{1, "firefox", 300, 5000}, {2, "firefox", 100, 1000}, {3, "git", 50, 50}, {4, "curl", 9, 9}},
                       prev, 2);
        QCOMPARE(r.size(), std::size_t(1));
        QCOMPARE(r[0].name, "firefox");
        QCOMPARE(r[0].tx, 150.0);
        QCOMPARE(r[0].rx, 2500.0);
        // a closed socket drops out; the new one now has a baseline
        r = rates({{4, "curl", 1009, 9}}, prev, 1);
        QCOMPARE(r.size(), std::size_t(1));
        QCOMPARE(r[0].name, "curl");
        QCOMPARE(r[0].tx, 1000.0);
        QCOMPARE(prev.size(), std::size_t(1));
    }
    void untracedSocketKeepsItsBaseline() {
        Counters prev;
        rates({{7, "", 0, 0}}, prev, 1);
        QVERIFY(rates({{7, "", 500, 500}}, prev, 1).empty());
        auto r = rates({{7, "ssh", 600, 500}}, prev, 1);
        QCOMPARE(r.size(), std::size_t(1));
        QCOMPARE(r[0].tx, 100.0);
    }
};

QTEST_GUILESS_MAIN(TstTalkers)
#include "tst_talkers.moc"
