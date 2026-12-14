#include <QTest>
#include <csignal>
#include <spawn.h>
#include <sys/wait.h>
#include <thread>

#include "core/collector.h"
#include "core/kill.h"
#include "core/origin.h"
#include "core/ports.h"
#include "core/problems.h"
#include "core/procfs.h"
#include "core/rules.h"
#include "core/update.h"

using namespace hx;

static procfs::ProcInfo proc(const char *comm, std::vector<std::string> cmd) {
    procfs::ProcInfo p;
    p.pid = 1;
    p.comm = comm;
    p.cmdline = std::move(cmd);
    return p;
}

static std::string ruleId(const char *comm, std::vector<std::string> cmd) {
    auto *r = rules::match(proc(comm, std::move(cmd)));
    return r ? std::string(r->id) : std::string("none");
}

class TstProcs : public QObject {
    Q_OBJECT
private slots:
    void problemsSayWhyWithMeasuredValues() {
        Snapshot snap;
        snap.ownUid = 1000;
        snap.ownPid = 1;
        Proc idle;
        idle.info.pid = 42;
        idle.info.ppid = 7;
        idle.info.uid = 1000;
        idle.info.comm = "mystery";
        idle.info.cmdline = {"mystery"};
        idle.info.rssBytes = 512ull << 20;
        idle.ageSecs = 3600;
        idle.cpuNow = 0.0;
        Proc busy = idle;
        busy.info.pid = 43;
        busy.info.comm = "spinner";
        busy.info.cmdline = {"spinner", "--forever"};
        busy.info.rssBytes = 10ull << 20;
        busy.cpuNow = 1.0;
        busy.cpuWindow = CpuWindow{1.5, 300};
        snap.procs[42] = idle;
        snap.procs[43] = busy;
        std::map<int, origin::Attribution> attrs{{42, {}}, {43, {}}};
        auto found = problems::detect(snap, attrs, {{"/usr/bin/crashy", 3, 77, 11}});
        QCOMPARE(found.size(), 3u);
        const problems::Problem *idleP = nullptr, *busyP = nullptr, *crashP = nullptr;
        for (const auto &p : found)
            (p.kind == problems::Kind::IdleHeavy      ? idleP
             : p.kind == problems::Kind::SustainedCpu ? busyP
                                                      : crashP) = &p;
        QVERIFY(idleP && busyP && crashP);
        QCOMPARE(idleP->pids, std::vector<int>{42});
        QCOMPARE(idleP->why.size(), 3u);
        QVERIFY(idleP->why[1].find("核") != std::string::npos);
        QCOMPARE(busyP->pids, std::vector<int>{43});
        // CPU in cores, never a bare percent
        QVERIFY(busyP->summary.find("1.5 核") != std::string::npos);
        for (const auto *p : {idleP, busyP, crashP}) {
            QVERIFY(!p->why.empty());
            QVERIFY(p->summary.find('%') == std::string::npos);
            for (const auto &w : p->why)
                QVERIFY2(w.find('%') == std::string::npos, w.c_str());
        }
        QVERIFY(crashP->pids.empty());
        QVERIFY(crashP->why[1].find("SIGSEGV") != std::string::npos);
        QCOMPARE(problems::signalName(6), std::string("SIGABRT"));
        QCOMPARE(problems::signalName(99), std::string("信号 99"));
    }

    void statWithSpacesAndParensInComm() {
        auto f = procfs::parseStat("42 (a (b) c) S 7 42 42 0 -1 4194560 100 0 0 0 30 12 0 0 20 0 3 0 5000 0 0");
        QVERIFY(f);
        QCOMPARE(f->comm, "a (b) c");
        QCOMPARE(f->state, 'S');
        QCOMPARE(f->ppid, 7);
        QCOMPARE(f->cpuTicks, 42u);
        QCOMPARE(f->startTicks, 5000u);
    }

    void knownCommandsMapToSpecificRules() {
        QCOMPARE(ruleId("node", {"node", "/x/node_modules/.bin/vite", "--port", "5173"}), "vite");
        QCOMPARE(ruleId("node", {"node", "/x/node_modules/.bin/docusaurus", "start"}), "docusaurus");
        QCOMPARE(ruleId("java",
                        {"/usr/lib/jvm/java-21/bin/java", "org.gradle.launcher.daemon.bootstrap.GradleDaemon", "8.7"}),
                 "gradle-daemon");
        QCOMPARE(ruleId("java", {"java", "org.jetbrains.kotlin.daemon.KotlinCompileDaemon"}), "kotlin-daemon");
        QCOMPARE(ruleId("headless_shell", {"/home/u/.cache/ms-playwright/chromium-1/headless_shell", "--headless"}),
                 "playwright");
        QCOMPARE(ruleId("verge-mihomo", {"/usr/bin/verge-mihomo", "-d", "/x"}), "mihomo");
        QCOMPARE(ruleId("qemu-system-x86", {"qemu-system-x86_64", "-m", "8G"}), "qemu");
        QCOMPARE(ruleId("Isolated Web Co", {"/usr/lib/firefox/firefox", "-contentproc"}), "firefox-child");
        QCOMPARE(ruleId("python3", {"python3", "-m", "uvicorn", "app:app"}), "uvicorn");
        QCOMPARE(ruleId("node", {"node", "server.js"}), "node");
        QCOMPARE(ruleId("mystery", {"mystery"}), "none");
    }

    void worktreeMarkersSplitProjectAndLabel() {
        auto w = origin::worktreeOf("/home/hx/code/HX-AIOA/.hxoa/workers/oa_2-7/.hxoa-wt/612-p3/web");
        QCOMPARE(w.project.value(), "/home/hx/code/HX-AIOA");
        QCOMPARE(w.worktree.value(), "workers/oa_2-7 / wt/612-p3");
        w = origin::worktreeOf("/x/blog/.wt/desk-lyrics/src");
        QCOMPARE(w.project.value(), "/x/blog");
        QCOMPARE(w.worktree.value(), "wt/desk-lyrics");
        w = origin::worktreeOf("/x/HX-UI/.tmp-check/wt/abc");
        QCOMPARE(w.project.value(), "/x/HX-UI");
        QCOMPARE(w.worktree.value(), "tmp-check/abc");
        w = origin::worktreeOf("/x/plain");
        QVERIFY(!w.project && !w.worktree);
    }

    void unitsAreReadFromTheCgroupLeaf() {
        using origin::SourceKind;
        auto app = [](const char *n) { return std::optional(origin::Unit{SourceKind::App, n}); };
        std::string base = "/user.slice/user-1000.slice/user@1000.service/app.slice/";
        QVERIFY(origin::unitFromCgroup(base + "app-org.kde.dolphin-17521.scope/main.scope") == app("dolphin"));
        QVERIFY(origin::unitFromCgroup(base + "app-firefox@b7eb349d.service") == app("firefox"));
        QVERIFY(origin::unitFromCgroup(base + "app-Clash\\x20Verge@autostart.service") == app("Clash Verge"));
        QVERIFY(origin::unitFromCgroup(base + "app-\\x2fhome\\x2fhx\\x2fBotArk\\x2d1.7.0.AppImage@36.service") ==
                app("BotArk-1.7.0.AppImage"));
        QVERIFY(origin::unitFromCgroup(base + "verge-mihomo.service") ==
                std::optional(origin::Unit{SourceKind::Unit, "verge-mihomo"}));
        QVERIFY(origin::unitFromCgroup(base + "dsh-subprocess-17159.scope") ==
                std::optional(origin::Unit{SourceKind::Agent, "dsh"}));
        QVERIFY(!origin::unitFromCgroup("/"));
    }

    void groupIdsAreStableAndMatchV021() {
        origin::Source s{origin::SourceKind::Agent, "Codex", 10};
        origin::Workspace w{std::string("/a"), std::nullopt, std::nullopt};
        QCOMPARE(origin::groupId(s, w), origin::groupId(s, w));
        QCOMPARE(origin::groupId(s, w).size(), 12u);
        // FNV-1a of Rust's `Agent|Codex|Some(10)|Some("/a")|None`
        std::uint64_t h = 0xcbf29ce484222325ull;
        for (unsigned char b : std::string("Agent|Codex|Some(10)|Some(\"/a\")|None"))
            h = (h ^ b) * 0x100000001b3ull;
        char buf[16];
        std::snprintf(buf, sizeof buf, "%012llx", (unsigned long long)(h & 0xffffffffffffull));
        QCOMPARE(origin::groupId(s, w), std::string(buf));
    }

    void onlyListeningRowsAreKept() {
        auto t =
            "  sl  local_address rem_address   st tx_queue rx_queue tr tm->when retrnsmt   uid  timeout inode\n"
            "   0: 0100007F:0C80 00000000:0000 0A 00000000:00000000 00:00000000 00000000  1000        0 55501 1 0\n"
            "   1: 0100007F:D2A4 0100007F:0C80 01 00000000:00000000 00:00000000 00000000  1000        0 55502 1 0";
        auto rows = ports::parseTcpTable(t);
        QCOMPARE(rows.size(), 1u);
        QCOMPARE(rows[0].first, 55501u);
        QCOMPARE(rows[0].second, 3200);
    }

    void crashesGroupByExe() {
        auto g = problems::parseCrashes("[{\"time\":1,\"pid\":5,\"uid\":1000,\"gid\":1000,\"sig\":6,\"corefile\":"
                                        "\"missing\",\"exe\":\"/a/np\",\"size\":null},"
                                        "{\"time\":2,\"pid\":6,\"uid\":1000,\"gid\":1000,\"sig\":11,\"corefile\":"
                                        "\"present\",\"exe\":\"/a/np\",\"size\":10},"
                                        "{\"time\":3,\"pid\":7,\"uid\":1000,\"gid\":1000,\"sig\":6,\"corefile\":"
                                        "\"missing\",\"exe\":\"/b/x\",\"size\":null}]");
        QCOMPARE(g.size(), 2u);
        QCOMPARE(g[0].exe, "/a/np");
        QCOMPARE(g[0].count, 2u);
        QCOMPARE(g[0].lastSignal, 11);
        QVERIFY(problems::parseCrashes("No coredumps found.").empty());
    }

    void endsAProcessWeStarted() {
        pid_t pid = 0;
        char a0[] = "sleep", a1[] = "30";
        char *argv[] = {a0, a1, nullptr};
        QCOMPARE(posix_spawnp(&pid, "sleep", nullptr, nullptr, argv, environ), 0);
        auto st = procfs::readStat(pid);
        QVERIFY(st);
        // reap in the background so the zombie disappears
        int status = 0;
        std::thread waiter([&] { waitpid(pid, &status, 0); });
        auto r = kill::end({{pid, st->startTicks}}, std::chrono::seconds(3));
        waiter.join();
        QCOMPARE(r.ended, std::vector<int>{pid});
        QVERIFY(r.ok());
        QVERIFY(WIFSIGNALED(status));
    }

    void versionsCompareByNumber() {
        QVERIFY(update::isNewer("v0.2.0", "0.1.0"));
        QVERIFY(update::isNewer("0.10.0", "0.9.9"));
        QVERIFY(!update::isNewer("v0.1.0", "0.1.0"));
        QVERIFY(!update::isNewer("0.1", "0.1.0"));
        QVERIFY(!update::isNewer("0.1.0", "0.1.1-devel"));
        QVERIFY(update::isNewer("0.3.0", "0.2.1-HEAD@74af227"));
    }

    void releaseComesFromRedirectAndZsync() {
        QCOMPARE(update::tagFromRedirect("https://github.com/o/r/releases/tag/v0.2.0").value(), "v0.2.0");
        QVERIFY(!update::tagFromRedirect("https://github.com/o/r/releases"));
        auto z = update::parseZsync(
            "zsync: 0.6.2\nFilename: a\nLength: 41077240\nSHA-1: A46F2380BDBC734DBE62E6226CB71A7D5AB2A871\n\n\x01\x02");
        QVERIFY(z);
        QCOMPARE(z->first, 41077240u);
        QCOMPARE(z->second, "a46f2380bdbc734dbe62e6226cb71a7d5ab2a871");
        QVERIFY(!update::parseZsync("zsync: 0.6.2\n\n"));
    }

    void launchCheckRunsAtMostDaily() {
        auto s = update::State::parse("auto=1\nlast=1000\n");
        QVERIFY(!s.due(1000 + 86400 - 1));
        QVERIFY(s.due(1000 + 86400));
        QVERIFY(!update::State::parse("auto=0").due(~0ull));
        QVERIFY(update::State::parse("").due(86400));
    }
};

QTEST_GUILESS_MAIN(TstProcs)
#include "tst_procs.moc"
