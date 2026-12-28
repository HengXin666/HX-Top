// `hx-top history`, `hx-top snapshots` and `hx-top record`
#include <QDateTime>
#include <QString>
#include <QTimeZone>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <limits>
#include <unistd.h>

#include "core/cli.h"
#include "core/format.h"
#include "core/history/history.h"
#include "core/history/recorder.h"
#include "core/history/timer.h"
#include "core/json.h"

namespace fs = std::filesystem;

namespace hx::cli {
namespace {

using namespace hx::history;

std::int64_t nowSecs() {
    return QDateTime::currentSecsSinceEpoch();
}

std::optional<std::string> optStr(Args args, std::string_view name) {
    auto it = std::find(args.begin(), args.end(), name);
    if (it == args.end())
        return std::nullopt;
    if (++it == args.end())
        throw UsageError(std::string(name) + " needs a value");
    return *it;
}

// 90s, 30m, 6h, 2d
std::int64_t parseDuration(const std::string &s) {
    if (s.empty())
        throw UsageError("empty duration");
    char unit = s.back();
    std::int64_t mul = unit == 's' ? 1 : unit == 'm' ? 60 : unit == 'h' ? 3600 : unit == 'd' ? 86400 : 0;
    const std::string digits = mul ? s.substr(0, s.size() - 1) : s;
    if (!mul)
        mul = 1;
    char *end = nullptr;
    double v = std::strtod(digits.c_str(), &end);
    if (end == digits.c_str() || *end || v < 0)
        throw UsageError("bad duration: " + s + " (e.g. 30m, 6h, 2d)");
    return std::int64_t(v * double(mul));
}

// unix seconds, -30m (ago), HH:MM[:SS] (the latest past one), YYYY-MM-DD HH:MM[:SS] or with a T, local time
std::int64_t parseTime(const std::string &s) {
    if (!s.empty() && s[0] == '-')
        return nowSecs() - parseDuration(s.substr(1));
    if (!s.empty() && std::all_of(s.begin(), s.end(), [](char c) { return c >= '0' && c <= '9'; }) && s.size() >= 9)
        return std::stoll(s);
    const auto q = QString::fromStdString(s).replace('T', ' ');
    for (const char *f : {"yyyy-MM-dd HH:mm:ss", "yyyy-MM-dd HH:mm"})
        if (auto dt = QDateTime::fromString(q, QString::fromLatin1(f)); dt.isValid())
            return dt.toSecsSinceEpoch();
    for (const char *f : {"HH:mm:ss", "HH:mm"})
        if (auto tm = QTime::fromString(q, QString::fromLatin1(f)); tm.isValid()) {
            auto dt = QDateTime(QDate::currentDate(), tm);
            if (dt.toSecsSinceEpoch() > nowSecs())
                dt = dt.addDays(-1);
            return dt.toSecsSinceEpoch();
        }
    throw UsageError("bad time: " + s + " (unix seconds, -30m, 14:05 or 2026-12-20 14:05)");
}

std::string clock(std::int64_t t) {
    return QDateTime::fromSecsSinceEpoch(t).toString(QStringLiteral("MM-dd HH:mm:ss")).toStdString();
}

std::uintmax_t sizeOf(const fs::path &p) {
    std::error_code ec;
    auto n = fs::file_size(p, ec);
    return ec ? 0 : n;
}

void writeSnapshot(json::Writer &w, const Snapshot &s) {
    w.raw(toJson(s));
}

void printSnapshot(const Snapshot &s) {
    std::printf("%s  %s  %.0f s  处理器 %.1f / %d 核  内存 %s / %s  (%s)\n", clock(s.t).c_str(),
                s.why == Why::Spike ? "尖峰" : "定时", s.secs, s.cpu, s.threads, format::bytes(s.memUsed).c_str(),
                format::bytes(s.memTotal).c_str(), s.by.c_str());
    for (const auto &p : s.top)
        std::printf("  %7d  %6.2f 核  %9s  %-10s %-16s  <- %d %s  %s\n", p.pid, p.cpu, format::bytes(p.rss).c_str(),
                    p.user.c_str(), p.name.c_str(), p.ppid, p.parent.c_str(), p.cmd.c_str());
}

int runHistory(Args args, bool json) {
    const auto now = nowSecs();
    const auto until = optStr(args, "--until") ? parseTime(*optStr(args, "--until")) : now;
    const auto since = optStr(args, "--since") ? now - parseDuration(*optStr(args, "--since")) : until - 24 * 3600;
    const auto dir = history::dir();
    auto buckets = readBuckets(dir, since, until);
    if (json) {
        json::Writer w;
        w.beginObject()
            .field("schema", "hx-top/1")
            .field("dir", dir.string())
            .field("since", (long long)since)
            .field("until", (long long)until)
            .field("unit", "cpu in busy cores, mem in bytes, avg and max over secs ending at t");
        w.key("points").beginArray();
        for (const auto &b : buckets)
            w.raw(toJson(b));
        w.endArray().endObject();
        return print(w.str());
    }
    if (buckets.empty()) {
        std::printf("%s 里这段时间没有记录 (hx-top record --enable 可在关掉 HX-Top 时继续记录)\n", dir.c_str());
        return 0;
    }
    for (const auto &b : buckets)
        std::printf("%s  %5.0f s  处理器 均 %5.1f 峰 %5.1f / %d 核  内存 均 %9s 峰 %9s\n", clock(b.t).c_str(), b.secs,
                    b.cpuAvg, b.cpuMax, b.threads, format::bytes(std::uint64_t(b.memAvg)).c_str(),
                    format::bytes(std::uint64_t(b.memMax)).c_str());
    return 0;
}

int runSnapshots(Args args, bool json) {
    const auto now = nowSecs();
    const auto dir = history::dir();
    std::vector<Snapshot> out;
    if (auto at = optStr(args, "--at")) {
        // the snapshot closest to that moment, within an hour
        const auto t = parseTime(*at);
        auto near = readSnapshots(dir, t - 3600, t + 3600);
        auto best = std::min_element(near.begin(), near.end(), [&](const Snapshot &a, const Snapshot &b) {
            return std::llabs(a.t - t) < std::llabs(b.t - t);
        });
        if (best != near.end())
            out.push_back(*best);
    } else {
        const auto until = optStr(args, "--until") ? parseTime(*optStr(args, "--until")) : now;
        const auto since = optStr(args, "--since") ? now - parseDuration(*optStr(args, "--since")) : until - 3600;
        out = readSnapshots(dir, since, until);
        if (has(args, "--spikes"))
            std::erase_if(out, [](const Snapshot &s) { return s.why != Why::Spike; });
        if (auto pid = opt(args, "--pid", 0); pid > 0)
            std::erase_if(out, [&](const Snapshot &s) {
                return std::none_of(s.top.begin(), s.top.end(), [&](const TopProc &p) { return p.pid == pid; });
            });
        const auto limit = std::size_t(std::max(1LL, opt(args, "--limit", 20)));
        if (out.size() > limit)
            out.erase(out.begin(), out.end() - std::ptrdiff_t(limit));
    }
    if (json) {
        json::Writer w;
        w.beginObject().field("schema", "hx-top/1").field("dir", dir.string());
        w.key("snapshots").beginArray();
        for (const auto &s : out)
            writeSnapshot(w, s);
        w.endArray().endObject();
        return print(w.str());
    }
    if (out.empty())
        std::printf("没有找到快照 (%s)\n", dir.c_str());
    for (const auto &s : out)
        printSnapshot(s);
    return 0;
}

int recordStatus(bool json) {
    const auto dir = history::dir();
    const auto timer = timerStatus();
    const bool installed = timer.installed, active = timer.active;
    int lock = lockWriter(dir);
    const bool appRecording = lock < 0;
    unlockWriter(lock);
    auto last = readSnapshots(dir, nowSecs() - 7 * 86400, std::numeric_limits<std::int64_t>::max());
    json::Writer w;
    w.beginObject()
        .field("schema", "hx-top/1")
        .field("dir", dir.string())
        .field("timer", installed ? timer.unit : std::string())
        .field("timerEverySecs", timer.everySecs)
        .field("timerActive", active)
        .field("appRecording", appRecording)
        .field("lastSnapshot", last.empty() ? 0LL : (long long)last.back().t)
        .field("metricsBytes", (unsigned long long)sizeOf(dir / "metrics.jsonl"))
        .field("snapshotsBytes", (unsigned long long)sizeOf(dir / "snapshots.jsonl"))
        .endObject();
    if (json)
        return print(w.str());
    std::printf("记录目录 %s\n后台定时器 %s\nHX-Top 正在记录 %s\n最近快照 %s\n占用 %s + %s\n", dir.c_str(),
                active      ? "开 (每分钟)"
                : installed ? "已安装但未运行"
                            : "关",
                appRecording ? "是" : "否", last.empty() ? "无" : clock(last.back().t).c_str(),
                format::bytes(sizeOf(dir / "metrics.jsonl")).c_str(),
                format::bytes(sizeOf(dir / "snapshots.jsonl")).c_str());
    return 0;
}

int recordEnable(long long every) {
    if (auto err = enableTimer(int(every)); !err.empty()) {
        std::fprintf(stderr, "hx-top: %s\n", err.c_str());
        return 1;
    }
    std::printf("已开启: 每 %lld 秒记录一次 (%s record)\n", every, selfExe().c_str());
    return 0;
}

int recordDisable() {
    disableTimer();
    std::printf("已关闭后台记录, 已删除单元文件; 记录保留在 %s\n", history::dir().c_str());
    return 0;
}

int runRecord(Args args, bool json) {
    if (has(args, "--status"))
        return recordStatus(json);
    if (has(args, "--enable"))
        return recordEnable(std::clamp(opt(args, "--every", 60), 15LL, 3600LL));
    if (has(args, "--disable"))
        return recordDisable();
    if (rewriteStaleService())
        reloadUnits();
    auto r = recordOnce(history::dir(), QDateTime::currentMSecsSinceEpoch());
    if (has(args, "--quiet"))
        return 0;
    if (json) {
        json::Writer w;
        w.beginObject()
            .field("schema", "hx-top/1")
            .field("wrote", r.wrote)
            .field("skipped", r.skipped)
            .field("primed", r.primed)
            .field("tooSoon", r.tooSoon);
        w.key("snapshot");
        if (r.snapshot)
            writeSnapshot(w, *r.snapshot);
        else
            w.null();
        w.endObject();
        return print(w.str());
    }
    if (r.skipped)
        std::printf("HX-Top 正在记录, 这次只更新了基线\n");
    else if (r.tooSoon)
        std::printf("距上次不到 5 秒, 这次不记\n");
    else if (r.primed)
        std::printf("已记下基线, 下一次运行起开始记录\n");
    else if (r.snapshot)
        printSnapshot(*r.snapshot);
    return 0;
}

} // namespace

int runHistoryCli(Args args, bool json) {
    return runHistory(args, json);
}
int runSnapshotsCli(Args args, bool json) {
    return runSnapshots(args, json);
}
int runRecordCli(Args args, bool json) {
    return runRecord(args, json);
}

} // namespace hx::cli
