#include <QTemporaryDir>
#include <QTest>

#include "core/history/history.h"
#include "core/history/recorder.h"
#include "core/history/timer.h"

#include <fstream>
#include <sstream>

using namespace hx::history;

namespace {

Reading reading(std::int64_t tMs, std::uint64_t total, std::uint64_t idle, std::vector<ProcStat> procs) {
    Reading r;
    r.tMs = tMs;
    r.cpuTotal = total;
    r.cpuIdle = idle;
    r.threads = 4;
    r.memTotal = 8ull << 30;
    r.memAvail = 6ull << 30;
    r.procs = std::move(procs);
    return r;
}

std::string slurp(const std::filesystem::path &p) {
    std::ifstream in(p);
    std::stringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

Details fake(int pid) {
    return {"hx", "/usr/bin/p" + std::to_string(pid), "p" + std::to_string(pid) + " --flag"};
}

} // namespace

class TestHistory : public QObject {
    Q_OBJECT
private slots:
    void diffRanksByTickDifference() {
        // pid 10 burned 50 ticks in 10 s at 100 Hz: 0.05 core; pid 20 started inside the interval with 300 ticks
        auto prev = reading(0, 1000, 600, {{1, 0, 5, 100, 10, "init"}, {10, 1, 50, 1000, 20, "busy"}});
        auto now =
            reading(10000, 1400, 700,
                    {{1, 0, 5, 100, 10, "init"}, {10, 1, 50, 1050, 20, "busy"}, {20, 10, 900, 300, 5000, "new"}});
        auto s = diff(prev, now, Why::Spike, "timer", 100, 4096, fake);
        QCOMPARE(s.t, 10);
        QCOMPARE(s.secs, 10.0);
        QCOMPARE(s.why, Why::Spike);
        // 300 of 400 ticks busy on 4 threads: 3 cores
        QCOMPARE(s.cpu, 3.0);
        QCOMPARE(s.memUsed, 2ull << 30);
        QCOMPARE(int(s.top.size()), 3);
        QCOMPARE(s.top[0].pid, 20);
        QCOMPARE(s.top[0].cpu, 0.3);
        QCOMPARE(s.top[0].parent, std::string("busy"));
        QCOMPARE(s.top[0].rss, 5000ull * 4096);
        QCOMPARE(s.top[0].cmd, std::string("p20 --flag"));
        QCOMPARE(s.top[1].pid, 10);
        QCOMPARE(s.top[1].cpu, 0.05);
    }

    void diffAddsLargestByRssAfterTopCpu() {
        std::vector<ProcStat> a, b;
        for (int pid = 1; pid <= 30; ++pid) {
            // pids 1..12 busy (more ticks for higher pids), 25..30 idle but huge
            const std::uint64_t rss = pid >= 25 ? 1'000'000 + pid : 100;
            a.push_back({pid, 1, 0, 0, rss, "p"});
            b.push_back({pid, 1, 0, pid <= 12 ? std::uint64_t(pid * 10) : 0, rss, "p"});
        }
        auto s = diff(reading(0, 0, 0, a), reading(1000, 400, 0, b), Why::Periodic, "app", 100, 4096, fake);
        QCOMPARE(int(s.top.size()), kTopByCpu + kTopByRss);
        QCOMPARE(s.top.front().pid, 12);
        for (int i = kTopByCpu; i < kTopByCpu + kTopByRss; ++i)
            QVERIFY(s.top[i].pid >= 25);
    }

    void jsonRoundTrip() {
        Snapshot s;
        s.t = 1766200000;
        s.secs = 60;
        s.why = Why::Spike;
        s.by = "app";
        s.cpu = 12.5;
        s.threads = 32;
        s.memUsed = 123;
        s.memTotal = 456;
        s.top.push_back({42, 1, "cc1plus", "/usr/bin/cc1plus", "cc1plus -O2 \"x\"", "hx", "make", 3.25, 789});
        auto back = parseSnapshot(toJson(s));
        QVERIFY(back);
        QCOMPARE(toJson(*back), toJson(s));
        Bucket b{1766200000, 60, 1.5, 4.25, 1000, 2000, 32, 4000};
        auto bb = parseBucket(toJson(b));
        QVERIFY(bb);
        QCOMPARE(toJson(*bb), toJson(b));
        QVERIFY(!parseSnapshot("{\"t\":1,\"to"));
    }

    void stateRoundTrip() {
        auto r = reading(5000, 10, 3, {{7, 0, 11, 12, 0, ""}, {3, 0, 1, 2, 0, ""}});
        auto back = deserialize(serialize(r));
        QVERIFY(back);
        QCOMPARE(back->tMs, 5000);
        QCOMPARE(int(back->procs.size()), 2);
        QCOMPARE(back->procs[0].pid, 3);
        QVERIFY(!deserialize("garbage"));
    }

    void bucketsCoarsenAfterTwoDaysAndExpire() {
        const std::int64_t now = 100 * 86400;
        std::vector<Bucket> in;
        // ten one-minute buckets three days ago land in one or two 10-minute buckets; one from 20 days ago goes
        for (int i = 0; i < 10; ++i)
            in.push_back({now - 3 * 86400 + i * 60, 60, double(i), double(i), 0, 0, 4, 0});
        in.push_back({now - 20 * 86400, 60, 1, 1, 0, 0, 4, 0});
        in.push_back({now - 60, 60, 2, 3, 0, 0, 4, 0});
        auto out = compact(in, now);
        QVERIFY(out.size() <= 3);
        QCOMPARE(out.back().t, now - 60);
        double secs = 0, peak = 0;
        for (std::size_t i = 0; i + 1 < out.size(); ++i) {
            secs += out[i].secs;
            peak = std::max(peak, out[i].cpuMax);
        }
        QCOMPARE(secs, 600.0);
        QCOMPARE(peak, 9.0);
        // compacting again changes nothing
        QCOMPARE(int(compact(out, now).size()), int(out.size()));
    }

    void snapshotsKeepHottestPerTenMinutesAndFitTheCap() {
        const std::int64_t now = 100 * 86400;
        std::vector<Snapshot> in;
        for (int i = 0; i < 10; ++i) {
            Snapshot s;
            s.t = now - 86400 + i * 60;
            s.cpu = i == 4 ? 20 : 1;
            in.push_back(s);
        }
        Snapshot recent;
        recent.t = now - 60;
        in.push_back(recent);
        auto out = compact(in, now);
        QVERIFY(std::any_of(out.begin(), out.end(), [](const Snapshot &s) { return s.cpu == 20; }));
        QVERIFY(out.size() <= 3);
        Limits tiny;
        tiny.maxFileBytes = 400;
        auto capped = compact(in, now, tiny);
        std::size_t bytes = 0;
        for (const auto &s : capped)
            bytes += toJson(s).size() + 1;
        QVERIFY(bytes <= 300);
        QCOMPARE(capped.back().t, now - 60);
    }

    void recordOncePrimesThenWritesAndYieldsToTheApp() {
        QTemporaryDir tmp;
        const std::filesystem::path dir = tmp.path().toStdString();
        auto first = recordOnce(dir, 1'000'000);
        QVERIFY(first.primed);
        QVERIFY(!first.wrote);
        QVERIFY(recordOnce(dir, 1'002'000).tooSoon);
        auto second = recordOnce(dir, 1'006'000);
        QVERIFY(second.wrote);
        QVERIFY(second.snapshot);
        QVERIFY(!second.snapshot->top.empty());
        QCOMPARE(int(readSnapshots(dir, 0, 1'000'000'000).size()), 1);
        QCOMPARE(int(readBuckets(dir, 0, 1'000'000'000).size()), 1);
        int held = lockWriter(dir);
        QVERIFY(held >= 0);
        auto third = recordOnce(dir, 1'012'000);
        QVERIFY(third.skipped);
        QCOMPARE(int(readSnapshots(dir, 0, 1'000'000'000).size()), 1);
        unlockWriter(held);
    }

    void recorderWritesMinuteBucketsAndSpikes() {
        QTemporaryDir tmp;
        const std::filesystem::path dir = tmp.path().toStdString();
        Recorder r(dir);
        QVERIFY(r.writing());
        Recorder second(dir);
        QVERIFY(!second.writing());
        const std::int64_t t0 = 60'000 * 1000;
        for (int s = 0; s < 61; ++s)
            r.tick(t0 + s * 1000, s == 30 ? 0.95 : 0.1, 4, 100, 1000, 0.8);
        auto buckets = readBuckets(dir, 0, 1'000'000'000);
        QCOMPARE(int(buckets.size()), 1);
        QCOMPARE(buckets[0].cpuMax, 0.95 * 4);
        auto snaps = readSnapshots(dir, 0, 1'000'000'000);
        QVERIFY(std::any_of(snaps.begin(), snaps.end(), [](const Snapshot &s) { return s.why == Why::Spike; }));
    }

    void recorderKeepsTheOpenMinuteOnClose() {
        QTemporaryDir tmp;
        const std::filesystem::path dir = tmp.path().toStdString();
        const std::int64_t t0 = 60'000 * 1000;
        {
            Recorder r(dir);
            for (int s = 0; s < 20; ++s)
                r.tick(t0 + s * 1000, s == 5 ? 0.5 : 0.1, 4, 100, 1000, 0.8);
            QCOMPARE(int(readBuckets(dir, 0, 1'000'000'000).size()), 0);
        }
        auto buckets = readBuckets(dir, 0, 1'000'000'000);
        QCOMPARE(int(buckets.size()), 1);
        QCOMPARE(buckets[0].cpuMax, 0.5 * 4);
        QCOMPARE(buckets[0].secs, 20.0);
        // and the lock is free again
        int fd = lockWriter(dir);
        QVERIFY(fd >= 0);
        unlockWriter(fd);
    }

    // An AppImage runs as two processes: the program and the FUSE server that unmounts after it exits.
    // systemd's default KillMode kills the server with the oneshot's cgroup and leaves a dead mount each run (#58).
    void recordServiceLetsTheAppImageUnmountAndOldUnitsAreRewritten() {
        QTemporaryDir tmp;
        qputenv("XDG_CONFIG_HOME", tmp.path().toUtf8());
        qputenv("APPIMAGE", "/opt/HX-Top.AppImage");
        const auto svc = std::filesystem::path(tmp.path().toStdString()) / "systemd/user/hx-top-record.service";
        std::filesystem::create_directories(svc.parent_path());
        const std::string old = "[Unit]\nDescription=HX-Top: record CPU and memory history and the top processes\n\n"
                                "[Service]\nType=oneshot\nExecStart=\"/opt/HX-Top.AppImage\" record --quiet\n"
                                "Nice=19\nIOSchedulingClass=idle\nLogLevelMax=warning\n";
        std::ofstream(svc) << old;

        QVERIFY(rewriteStaleService());
        const auto now = slurp(svc);
        QVERIFY(now.find("ExecStart=\"/opt/HX-Top.AppImage\" record --quiet\n") != std::string::npos);
        QVERIFY(now.find("KillMode=process\n") != std::string::npos);
        QVERIFY(!rewriteStaleService());

        // a unit that runs another binary (a dev build recording by hand) is left alone
        std::ofstream(svc, std::ios::trunc) << old;
        qputenv("APPIMAGE", "/home/me/build/hx-top");
        QVERIFY(!rewriteStaleService());
        QCOMPARE(slurp(svc), old);
        qunsetenv("APPIMAGE");
        qunsetenv("XDG_CONFIG_HOME");
    }
};

QTEST_GUILESS_MAIN(TestHistory)
#include "tst_history.moc"
