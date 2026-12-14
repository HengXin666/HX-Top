#include <QTest>
#include <atomic>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <sys/stat.h>
#include <unistd.h>

#include "core/format.h"
#include "core/json.h"
#include "core/run.h"
#include "core/storage/clean.h"
#include "core/storage/mounts.h"
#include "core/storage/selection.h"
#include "core/update.h"

using namespace hx;
using namespace hx::storage;
namespace fs = std::filesystem;

namespace {

std::atomic<int> seq{0};

// a temp tree of the test's own; never touches real user files
struct Tmp {
    std::string p;
    explicit Tmp(const char *tag) {
        p = (fs::temp_directory_path() /
             ("hx-top-test-" + std::string(tag) + "-" + std::to_string(::getpid()) + "-" + std::to_string(seq++)))
                .string();
        fs::remove_all(p);
        fs::create_directories(p);
        p = fs::canonical(p).string();
    }
    ~Tmp() {
        run::capture({"chmod", "-R", "u+rwx", p});
        std::error_code ec;
        fs::remove_all(p, ec);
    }
    std::string operator/(const std::string &rel) const { return p + "/" + rel; }
};

void write(const std::string &p, std::size_t bytes) {
    fs::create_directories(fs::path(p).parent_path());
    std::ofstream(p, std::ios::binary) << std::string(bytes, '\x07');
}

std::uint64_t blocks(const std::string &p) {
    struct stat st;
    ::lstat(p.c_str(), &st);
    return std::uint64_t(st.st_blocks) * 512;
}

void age(const std::string &p, int days) {
    timespec ts[2];
    ts[0].tv_sec = ts[1].tv_sec = ::time(nullptr) - days * 86400;
    ts[0].tv_nsec = ts[1].tv_nsec = 0;
    QCOMPARE(::utimensat(AT_FDCWD, p.c_str(), ts, 0), 0);
}

void git(const std::string &dir, std::vector<std::string> args) {
    std::vector<std::string> argv = {
        "git", "-C", dir, "-c", "user.name=t", "-c", "user.email=t@t", "-c", "init.defaultBranch=main"};
    argv.insert(argv.end(), args.begin(), args.end());
    QVERIFY(run::capture(argv).ok());
}

Rule testRule(bool permanentOk, bool trashOk = true, bool infoOnly = false, std::string_view id = "pip") {
    return Rule{id, "", "", Risk::Low, true, permanentOk, trashOk, infoOnly, 0, TargetKind::Home, ".cache/pip"};
}

Env envFor(const std::string &home) {
    return Env{home, ::getuid(), home + "/.local/share/Trash", home + "/.local/state/hx-top/clean.log"};
}

} // namespace

class TstStorage : public QObject {
    Q_OBJECT
private slots:
    void systemAndDataDisksSplit() {
        auto f = [](const char *m) { return Filesystem{"", m, "", 1, 0, 1}; };
        for (auto m : {"/", "/boot", "/boot/efi", "/home", "/var/lib/docker"})
            QVERIFY2(f(m).isSystem(), m);
        for (auto m : {"/data/games", "/srv/p8", "/mnt/usb", "/run/media/hx/x", "/homework"})
            QVERIFY2(!f(m).isSystem(), m);
        std::vector<Filesystem> list{f("/"), f("/home"), f("/data/games")};
        QCOMPARE(containing(list, "/home/hx")->mount, "/home");
        QCOMPARE(containing(list, "/tmp/x")->mount, "/");
    }

    void keepsRealFilesystemsOncePerDevice() {
        auto got = parseMounts("proc /proc proc rw 0 0\n/dev/nvme1n1p3 /home ext4 rw 0 0\n"
                               "/dev/nvme0n1p2 / btrfs rw 0 0\n/dev/nvme0n1p2 /var/lib/x btrfs rw 0 0\n"
                               "tmpfs /tmp tmpfs rw 0 0\n/dev/sda1 /media/My\\040Disk vfat rw 0 0\n");
        QCOMPARE(got.size(), 3u);
        QCOMPARE(std::get<1>(got[1]), "/");
        QCOMPARE(std::get<1>(got[2]), "/media/My Disk");
    }

    void deviceFractionSumsPartitions() {
        std::vector<Filesystem> list{{"/dev/nvme1n1p3", "/", "ext4", 100, 90, 0},
                                     {"/dev/nvme1n1p1", "/", "ext4", 100, 10, 0},
                                     {"/dev/sda1", "/", "ext4", 1, 1, 0}};
        QCOMPARE(deviceUsedFraction(list, "nvme1n1").value(), 0.5);
        QVERIFY(!deviceUsedFraction(list, "nvme0n1"));
    }

    void rulesFallIntoCategories() {
        QVERIFY(cleanRule("trash")->category() == Category::Trash);
        QVERIFY(cleanRule("uv")->category() == Category::Cache);
        QVERIFY(cleanRule("node-modules")->category() == Category::Build);
        for (const auto &r : cleanRules())
            if (r.infoOnly)
                QVERIFY(r.category() == Category::Info);
    }

    void scanCountsBlocksAndHardlinksOnce() {
        Tmp t("scan");
        write(t / "a/big", 1 << 20);
        write(t / "a/b/small", 100);
        fs::create_directories(t / "c");
        // the link sits next to its target: which of the two names the scan meets first depends on readdir order
        fs::create_hard_link(t / "a/big", t / "a/link");
        auto tree = scan(t.p, 5);
        QVERIFY(tree);
        QCOMPARE(tree->stats.hardlinks, 1u);
        QCOMPARE(tree->stats.files, 2u);
        auto expect = blocks(t.p) + blocks(t / "a") + blocks(t / "a/b") + blocks(t / "c") + blocks(t / "a/big") +
                      blocks(t / "a/b/small");
        QCOMPARE(tree->stats.bytes, expect);
        auto a = tree->find(t / "a");
        QVERIFY(a);
        QCOMPARE(tree->node(*a).allFiles, 2u);
        QCOMPARE(tree->children(0).front(), *a);
        QCOMPARE(tree->path(*a), t / "a");
        QCOMPARE(fs::path(tree->filePath(tree->topFiles[0])).parent_path(), fs::path(t / "a"));
    }

    void scanNeverFollowsSymlinks() {
        Tmp t("symlink"), outside("symlink-target");
        write(outside / "huge", 4 << 20);
        fs::create_directories(t / "d");
        fs::create_directory_symlink(outside.p, t / "d/to-dir");
        fs::create_symlink(outside / "huge", t / "to-file");
        auto tree = scan(t.p, 5);
        QVERIFY(tree->stats.bytes < (1u << 20));
        QCOMPARE(tree->stats.files, 2u);
        QVERIFY(!tree->find(t / "d/to-dir"));
    }

    void scanSurvivesUnreadableDirs() {
        if (::geteuid() == 0)
            QSKIP("root reads everything");
        Tmp t("perm");
        write(t / "open/f", 10);
        write(t / "locked/secret", 10);
        fs::permissions(t / "locked", fs::perms::none);
        auto tree = scan(t.p, 5);
        QCOMPARE(tree->stats.errors, 1u);
        QVERIFY(tree->node(*tree->find(t / "locked")).unreadable);
        QCOMPARE(tree->stats.files, 1u);
    }

    void scanCanBeCancelled() {
        Tmp t("cancel");
        for (int i = 0; i < 500; ++i)
            write(t / ("d" + std::to_string(i) + "/e/f"), 10);
        auto s = Scan::start(t.p, 0);
        s->cancel();
        auto tree = s->join();
        // a small walk on a fast machine can end before the flag lands; then it must be whole
        QVERIFY(tree.stats.cancelled || tree.stats.files == 500);
    }

    void rulesFindCachesAndOldArtifactsOnly() {
        Tmp t("rules");
        auto home = t.p;
        write(t / ".cache/pip/http/x", 5000);
        write(t / "code/proj/Cargo.toml", 10);
        fs::create_directories(t / "code/proj/.git");
        write(t / "code/proj/target/debug/bin", 9000);
        write(t / "code/fresh/Cargo.toml", 10);
        fs::create_directories(t / "code/fresh/.git");
        write(t / "code/fresh/target/debug/bin", 9000);
        write(t / "code/notcargo/target/x", 9000);
        // old build output, but the repository was committed to just now
        write(t / "code/active/Cargo.toml", 10);
        write(t / "code/active/.git/index", 10);
        write(t / "code/active/target/debug/bin", 9000);
        write(t / "code/web/package.json", 10);
        fs::create_directories(t / "code/web/.git");
        write(t / "code/web/node_modules/dep/package.json", 10);
        write(t / "code/web/node_modules/dep/node_modules/inner/f", 100);
        write(t / "code/web/node_modules/dep/build/out", 100);
        for (auto d : {"code/proj/target/debug", "code/proj/target", "code/proj/.git", "code/proj",
                       "code/active/target/debug", "code/active/target", "code/active/.git", "code/active",
                       "code/web/node_modules/dep/node_modules", "code/web/node_modules/dep/build",
                       "code/web/node_modules/dep", "code/web/node_modules", "code/web/.git", "code/web"})
            age(t / d, 60);
        auto tree = scan(home, 0);
        auto list = suggest(&*tree, home);
        auto byRule = [&](std::string_view r) {
            std::vector<Suggestion> out;
            for (auto &s : list)
                if (s.rule->id == r)
                    out.push_back(s);
            return out;
        };
        auto pip = byRule("pip");
        QCOMPARE(pip.size(), 1u);
        QVERIFY(pip[0].bytes >= 5000 && pip[0].rule->permanentOk && pip[0].rule->regenerable);
        auto targets = byRule("rust-target");
        QCOMPARE(targets.size(), 1u);
        QCOMPARE(targets[0].path, t / "code/proj/target");
        QCOMPARE(byRule("node-modules").size(), 1u);
        QVERIFY(byRule("web-build").empty());
        for (auto &s : list)
            QVERIFY(s.path != t / "code/notcargo/target");
        QCOMPARE(suggest(&*tree, home)[0].id, list[0].id);
    }

    void worktreeNeedsCleanAndMerged() {
        Tmp t("wt");
        auto repo = t / "repo";
        fs::create_directories(repo);
        git(repo, {"init", "-q"});
        write(repo + "/a", 1);
        git(repo, {"add", "a"});
        git(repo, {"commit", "-qm", "a"});
        auto wt = repo + "/.hxoa-wt/one";
        git(repo, {"worktree", "add", "-q", "-b", "one", wt});
        QCOMPARE(worktreeNotDone(wt), "");
        write(wt + "/dirty", 1);
        QCOMPARE(worktreeNotDone(wt), "有未提交的改动");
        git(wt, {"add", "dirty"});
        git(wt, {"commit", "-qm", "d"});
        QCOMPARE(worktreeNotDone(wt), "分支还没合进主线");
    }

    void safetyRefusesWhatItMust() {
        Tmp t("safety");
        auto home = t / "home";
        auto env = envFor(home);
        write(home + "/repo/.git/objects/x", 1);
        write(home + "/real/f", 1);
        fs::create_directory_symlink(home + "/real", home + "/link");
        auto ok = testRule(true), noPerm = testRule(false), info = testRule(true, true, true);
        auto refuse = [&](const std::string &p, Mode m, const Rule &r) {
            return refusal(p, m, Suggestion{"t", &r, p, 42, std::nullopt}, env);
        };
        QVERIFY(refuse(home + "/repo/.git/objects", Mode::Trash, ok).find(".git") != std::string::npos);
        QVERIFY(refuse(home + "/link", Mode::Trash, ok).find("符号链接") != std::string::npos);
        QVERIFY(refuse(home + "/link/f", Mode::Trash, ok).find("符号链接") != std::string::npos);
        QVERIFY(!refuse("/etc/hostname", Mode::Trash, ok).empty());
        QVERIFY(!refuse("/usr", Mode::Permanent, ok).empty());
        QVERIFY(!refuse(home, Mode::Trash, ok).empty());
        QVERIFY(!refuse(home + "/real/../real", Mode::Trash, ok).empty());
        QVERIFY(refuse(home + "/real", Mode::Permanent, noPerm).find("回收站") != std::string::npos);
        QCOMPARE(refuse(home + "/real", Mode::Trash, noPerm), "");
        QVERIFY(!refuse(home + "/real", Mode::Trash, info).empty());
    }

    void trashFollowsTheSpecAndLogs() {
        Tmp t("trash");
        auto home = t / "home";
        auto env = envFor(home);
        write(home + "/.cache/pip/a b/x", 10);
        write(home + "/dup/.cache/pip/z", 10);
        auto r = testRule(true);
        auto rep = clean({{"t", &r, home + "/.cache/pip", 42, std::nullopt}}, Mode::Trash, env);
        QVERIFY(rep.refused.empty() && rep.failed.empty());
        QVERIFY(!fs::exists(home + "/.cache/pip"));
        QVERIFY(fs::exists(env.trash + "/files/pip/a b/x"));
        auto info = format::readFile(env.trash + "/info/pip.trashinfo");
        QVERIFY(info.find("Path=" + home + "/.cache/pip\n") != std::string::npos);
        QVERIFY(info.find("DeletionDate=") != std::string::npos);
        clean({{"t", &r, home + "/dup/.cache/pip", 42, std::nullopt}}, Mode::Trash, env);
        QVERIFY(fs::exists(env.trash + "/files/pip.2/z"));
        auto log = format::readFile(env.log);
        QCOMPARE(std::count(log.begin(), log.end(), '\n'), 2);
        QVERIFY(log.find(" trash 42 ") != std::string::npos);
        // emptying the trash removes its contents but keeps the folders
        auto trashRule = testRule(true, false, false, "trash");
        Suggestion empty{"t", &trashRule, env.trash, 42, std::nullopt};
        QCOMPARE(clean({empty}, Mode::Trash, env).refused.size(), 1u);
        auto r2 = clean({empty}, Mode::Permanent, env);
        QVERIFY(r2.failed.empty() && r2.refused.empty());
        QVERIFY(fs::is_directory(env.trash + "/files"));
        QVERIFY(fs::is_empty(env.trash + "/files"));
    }

    void suggestionsGroupByCategoryThenRule() {
        auto cachePip = testRule(true, true, false, "pip"), cacheUv = testRule(true, true, false, "uv");
        auto info = testRule(false, false, true, "pacman");
        const Rule *rust = cleanRule("rust-target");
        QVERIFY(rust && rust->category() == Category::Build);
        QCOMPARE(cachePip.category(), Category::Cache);
        std::vector<Suggestion> list = {
            {"a", rust, "/h/p1/target", 300, std::nullopt},        {"b", &cachePip, "/h/.cache/pip", 50, std::nullopt},
            {"c", rust, "/h/p2/target", 900, std::nullopt},        {"d", &cacheUv, "/h/.cache/uv", 70, std::nullopt},
            {"e", &info, "/var/cache/pacman", 5000, std::nullopt},
        };
        auto groups = groupSuggestions(list);
        QCOMPARE(groups.size(), 3u);
        // categories keep the table order, whatever the sizes
        QCOMPARE(groups[0].category, Category::Cache);
        QCOMPARE(groups[1].category, Category::Build);
        QCOMPARE(groups[0].bytes, 120u);
        QCOMPARE(groups[0].count, 2u);
        QCOMPARE(groups[0].rules.size(), 2u);
        // rules largest first, items largest first
        QCOMPARE(groups[0].rules[0].rule->id, std::string_view("uv"));
        QCOMPARE(groups[1].rules.size(), 1u);
        QCOMPARE(groups[1].rules[0].items, (std::vector<std::size_t>{2, 0}));
        QCOMPARE(groups[1].bytes, 1200u);
        QCOMPARE(groups[2].selectable, 0u);
        QVERIFY(groupSuggestions({}).empty());
    }

    void selectionPicksGroupsAndAllButNeverInfo() {
        auto pip = testRule(true), keepOnly = testRule(false, true, false, "trash-ish");
        auto info = testRule(false, false, true, "pacman");
        std::vector<Suggestion> list = {{"a", &pip, "/h/a", 10, std::nullopt},
                                        {"b", &keepOnly, "/h/b", 20, std::nullopt},
                                        {"c", &info, "/var/c", 40, std::nullopt}};
        Selection sel;
        QCOMPARE(sel.state(list, {0, 1, 2}), Check::None);
        sel.setAll(list, true);
        QCOMPARE(sel.count(), 2u);
        QVERIFY(!sel.contains("c"));
        QCOMPARE(sel.bytes(list), 30u);
        // info-only items do not count against "all"
        QCOMPARE(sel.state(list, {0, 1, 2}), Check::All);
        QVERIFY(!sel.permanentOk(list));
        QVERIFY(!sel.toggle(list[2]));
        QVERIFY(sel.toggle(list[1]));
        QCOMPARE(sel.state(list, {0, 1}), Check::Some);
        QVERIFY(sel.permanentOk(list));
        QCOMPARE(sel.count(list, {0, 1}), 1u);
        QCOMPARE(sel.bytes(list, {1}), 0u);
        sel.set(list, {1}, true);
        QCOMPARE(sel.picked(list).size(), 2u);
        QCOMPARE(sel.picked(list)[0].id, std::string("a"));
        sel.set(list, {0, 1}, false);
        QCOMPARE(sel.count(), 0u);
        sel.setAll(list, true);
        // what was removed drops out of the selection
        sel.retain({list[1]});
        QCOMPARE(sel.count(), 1u);
        QVERIFY(sel.contains("b"));
        sel.setAll(list, false);
        QCOMPARE(sel.state(list, {0, 1}), Check::None);
        QCOMPARE(checkKey(Check::Some), std::string_view("some"));
    }

    void cleanReportsProgressAndStopsWhenCancelled() {
        Tmp t("progress");
        auto home = t / "home";
        auto env = envFor(home);
        auto r = testRule(true);
        std::vector<Suggestion> items;
        for (int i = 0; i < 4; ++i) {
            write(home + "/.cache/pip" + std::to_string(i) + "/x", 10);
            items.push_back(
                {"s" + std::to_string(i), &r, home + "/.cache/pip" + std::to_string(i), 100u + i, std::nullopt});
        }
        // one that a safety rule refuses still counts as handled
        items.push_back({"gone", &r, home + "/.cache/missing", 7, std::nullopt});
        std::vector<CleanProgress> seen;
        CleanControl ctl;
        ctl.onProgress = [&](const CleanProgress &p) { seen.push_back(p); };
        auto rep = clean(items, Mode::Permanent, env, ctl);
        QCOMPARE(rep.removed.size(), 4u);
        QCOMPARE(rep.refused.size(), 1u);
        QVERIFY(!rep.cancelled && rep.skipped.empty());
        // once before each item, once at the end
        QCOMPARE(seen.size(), 6u);
        QCOMPARE(seen[0].done, 0u);
        QCOMPARE(seen[0].total, 5u);
        QCOMPARE(seen[0].current, home + "/.cache/pip0");
        QCOMPARE(seen[0].bytesTotal, 413u);
        QCOMPARE(seen[2].done, 2u);
        QCOMPARE(seen[2].freed, 201u);
        QCOMPARE(seen.back().done, 5u);
        QCOMPARE(seen.back().bytesDone, 413u);
        QCOMPARE(seen.back().freed, 406u);
        QCOMPARE(seen.back().problems, 1u);
        QVERIFY(seen.back().current.empty());
        for (std::size_t i = 1; i < seen.size(); ++i)
            QVERIFY(seen[i].done >= seen[i - 1].done);

        // cancelling after the first item leaves the rest untouched and listed
        std::vector<Suggestion> more;
        for (int i = 0; i < 3; ++i) {
            write(home + "/.cache/uv" + std::to_string(i) + "/x", 10);
            more.push_back({"u" + std::to_string(i), &r, home + "/.cache/uv" + std::to_string(i), 10, std::nullopt});
        }
        std::atomic<bool> stop{false};
        CleanControl halt;
        halt.cancel = &stop;
        halt.onProgress = [&](const CleanProgress &p) {
            if (p.done == 1)
                stop = true;
        };
        auto cut = clean(more, Mode::Trash, env, halt);
        QVERIFY(cut.cancelled);
        QCOMPARE(cut.removed.size(), 1u);
        QCOMPARE(cut.skipped.size(), 2u);
        QVERIFY(fs::exists(home + "/.cache/uv1/x") && fs::exists(home + "/.cache/uv2/x"));
        json::Writer w;
        cut.write(w);
        QVERIFY(w.str().find("\"cancelled\"") != std::string::npos);
        // a run that was not cancelled writes the same JSON as before (the CLI never cancels)
        json::Writer plain;
        rep.write(plain);
        QVERIFY(plain.str().find("cancelled") == std::string::npos);
        QVERIFY(plain.str().find("skipped") == std::string::npos);
    }

    void installReplacesTheTargetOnlyAfterVerifying() {
        Tmp t("update");
        std::string body = std::string("\x7f"
                                       "ELF\x02\x01\x01\x00"
                                       "AI\x02",
                                       11) +
                           std::string(100, '\0');
        std::ofstream(t / "new.AppImage", std::ios::binary) << body;
        std::ofstream(t / "HX-Top.AppImage") << "old";
        fs::permissions(t / "HX-Top.AppImage", fs::perms::owner_all);
        update::Release rel{
            "v9", "9", "HX-Top-9-x86_64.AppImage", "file://" + (t / "new.AppImage"), body.size(), std::string(40, '0'),
            ""};
        auto noop = [](std::uint64_t, std::uint64_t) {};
        QVERIFY_THROWS_EXCEPTION(std::runtime_error, update::install(rel, t / "HX-Top.AppImage", noop));
        QCOMPARE(format::readFile(t / "HX-Top.AppImage"), "old");
        rel.sha1 = update::sha1Of(t / "new.AppImage");
        update::install(rel, t / "HX-Top.AppImage", noop);
        QCOMPARE(format::readFile(t / "HX-Top.AppImage"), body);
        struct stat st;
        ::stat((t / "HX-Top.AppImage").c_str(), &st);
        QCOMPARE(int(st.st_mode & 0777), 0700);
    }
};

QTEST_GUILESS_MAIN(TstStorage)
#include "tst_storage.moc"
