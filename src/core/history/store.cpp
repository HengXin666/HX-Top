#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <limits>
#include <map>
#include <system_error>

#include "core/history/history.h"
#include "core/json.h"

namespace fs = std::filesystem;

namespace hx::history {

namespace {

constexpr const char *kBuckets = "metrics.jsonl";
constexpr const char *kSnaps = "snapshots.jsonl";
constexpr const char *kStamp = "compacted";
constexpr std::int64_t kCompactEverySecs = 3600;

double round3(double v) {
    return std::round(v * 1000.0) / 1000.0;
}

std::string str(const QJsonValue &v) {
    return v.toString().toStdString();
}

template <class T, class Parse>
std::vector<T> readLines(const fs::path &file, std::int64_t since, std::int64_t until, Parse parse) {
    std::vector<T> out;
    std::ifstream in(file);
    std::string line;
    while (std::getline(in, line))
        if (auto r = parse(line); r && r->t >= since && r->t <= until)
            out.push_back(std::move(*r));
    std::stable_sort(out.begin(), out.end(), [](const T &a, const T &b) { return a.t < b.t; });
    return out;
}

void appendLine(const fs::path &dir, const char *name, const std::string &line) {
    std::error_code ec;
    fs::create_directories(dir, ec);
    std::ofstream out(dir / name, std::ios::app);
    out << line << '\n';
}

template <class T> bool rewrite(const fs::path &file, const std::vector<T> &items) {
    auto tmp = file;
    tmp += ".tmp";
    {
        std::ofstream out(tmp, std::ios::trunc);
        if (!out)
            return false;
        for (const auto &x : items)
            out << toJson(x) << '\n';
        if (!out)
            return false;
    }
    std::error_code ec;
    fs::rename(tmp, file, ec);
    return !ec;
}

std::uintmax_t sizeOf(const fs::path &p) {
    std::error_code ec;
    auto n = fs::file_size(p, ec);
    return ec ? 0 : n;
}

} // namespace

std::string_view key(Why w) {
    return w == Why::Spike ? "spike" : "periodic";
}

fs::path dir() {
    if (const char *d = std::getenv("HX_TOP_STATE_DIR"); d && *d)
        return d;
    if (const char *x = std::getenv("XDG_STATE_HOME"); x && *x)
        return fs::path(x) / "hx-top";
    const char *home = std::getenv("HOME");
    return fs::path(home ? home : "/tmp") / ".local/state/hx-top";
}

std::string toJson(const Bucket &b) {
    json::Writer w;
    w.beginObject().field("t", (long long)b.t).field("s", round3(b.secs));
    w.key("cpu").beginArray().value(round3(b.cpuAvg)).value(round3(b.cpuMax)).endArray();
    w.key("mem").beginArray().value((unsigned long long)b.memAvg).value((unsigned long long)b.memMax).endArray();
    w.field("threads", b.threads).field("memTotal", (unsigned long long)b.memTotal).endObject();
    return w.take();
}

std::string toJson(const Snapshot &s) {
    json::Writer w;
    w.beginObject()
        .field("t", (long long)s.t)
        .field("s", round3(s.secs))
        .field("why", key(s.why))
        .field("by", s.by)
        .field("cpu", round3(s.cpu))
        .field("threads", s.threads)
        .field("memUsed", (unsigned long long)s.memUsed)
        .field("memTotal", (unsigned long long)s.memTotal);
    w.key("top").beginArray();
    for (const auto &p : s.top)
        w.beginObject()
            .field("pid", p.pid)
            .field("ppid", p.ppid)
            .field("name", p.name)
            .field("parent", p.parent)
            .field("user", p.user)
            .field("cpu", round3(p.cpu))
            .field("rss", (unsigned long long)p.rss)
            .field("exe", p.exe)
            .field("cmd", p.cmd)
            .endObject();
    w.endArray().endObject();
    return w.take();
}

std::optional<Bucket> parseBucket(std::string_view line) {
    auto doc = QJsonDocument::fromJson(QByteArray(line.data(), qsizetype(line.size())));
    if (!doc.isObject())
        return std::nullopt;
    auto o = doc.object();
    if (!o.contains("t") || !o.value("cpu").isArray())
        return std::nullopt;
    Bucket b;
    b.t = o.value("t").toInteger();
    b.secs = o.value("s").toDouble();
    auto c = o.value("cpu").toArray(), m = o.value("mem").toArray();
    b.cpuAvg = c.at(0).toDouble();
    b.cpuMax = c.at(1).toDouble();
    b.memAvg = m.at(0).toDouble();
    b.memMax = m.at(1).toDouble();
    b.threads = o.value("threads").toInt();
    b.memTotal = std::uint64_t(o.value("memTotal").toDouble());
    return b;
}

std::optional<Snapshot> parseSnapshot(std::string_view line) {
    auto doc = QJsonDocument::fromJson(QByteArray(line.data(), qsizetype(line.size())));
    if (!doc.isObject())
        return std::nullopt;
    auto o = doc.object();
    if (!o.contains("t") || !o.value("top").isArray())
        return std::nullopt;
    Snapshot s;
    s.t = o.value("t").toInteger();
    s.secs = o.value("s").toDouble();
    s.why = o.value("why").toString() == "spike" ? Why::Spike : Why::Periodic;
    s.by = str(o.value("by"));
    s.cpu = o.value("cpu").toDouble();
    s.threads = o.value("threads").toInt();
    s.memUsed = std::uint64_t(o.value("memUsed").toDouble());
    s.memTotal = std::uint64_t(o.value("memTotal").toDouble());
    for (const auto &v : o.value("top").toArray()) {
        auto p = v.toObject();
        s.top.push_back({p.value("pid").toInt(), p.value("ppid").toInt(), str(p.value("name")), str(p.value("exe")),
                         str(p.value("cmd")), str(p.value("user")), str(p.value("parent")), p.value("cpu").toDouble(),
                         std::uint64_t(p.value("rss").toDouble())});
    }
    return s;
}

std::vector<Bucket> readBuckets(const fs::path &dir, std::int64_t since, std::int64_t until) {
    return readLines<Bucket>(dir / kBuckets, since, until, parseBucket);
}

std::vector<Snapshot> readSnapshots(const fs::path &dir, std::int64_t since, std::int64_t until) {
    return readLines<Snapshot>(dir / kSnaps, since, until, parseSnapshot);
}

void append(const fs::path &dir, const Bucket &b) {
    appendLine(dir, kBuckets, toJson(b));
}

void append(const fs::path &dir, const Snapshot &s) {
    appendLine(dir, kSnaps, toJson(s));
}

std::vector<Bucket> compact(std::vector<Bucket> buckets, std::int64_t now, const Limits &lim) {
    std::stable_sort(buckets.begin(), buckets.end(), [](const Bucket &a, const Bucket &b) { return a.t < b.t; });
    std::vector<Bucket> out;
    std::map<std::int64_t, Bucket> coarse;
    for (const auto &b : buckets) {
        if (b.t < now - lim.keepBucketsSecs)
            continue;
        if (b.t >= now - lim.fineBucketsSecs) {
            out.push_back(b);
            continue;
        }
        auto [it, fresh] = coarse.try_emplace(b.t / lim.coarseSecs, b);
        if (fresh)
            continue;
        auto &c = it->second;
        const double secs = c.secs + b.secs;
        if (secs > 0) {
            c.cpuAvg = (c.cpuAvg * c.secs + b.cpuAvg * b.secs) / secs;
            c.memAvg = (c.memAvg * c.secs + b.memAvg * b.secs) / secs;
        }
        c.secs = secs;
        c.cpuMax = std::max(c.cpuMax, b.cpuMax);
        c.memMax = std::max(c.memMax, b.memMax);
        c.t = b.t;
        c.threads = b.threads;
        c.memTotal = b.memTotal;
    }
    std::vector<Bucket> merged;
    merged.reserve(coarse.size() + out.size());
    for (auto &[k, b] : coarse)
        merged.push_back(b);
    merged.insert(merged.end(), out.begin(), out.end());
    return merged;
}

std::vector<Snapshot> compact(std::vector<Snapshot> snaps, std::int64_t now, const Limits &lim) {
    std::stable_sort(snaps.begin(), snaps.end(), [](const Snapshot &a, const Snapshot &b) { return a.t < b.t; });
    std::vector<Snapshot> kept;
    std::map<std::int64_t, std::size_t> hottest; // 10-minute window -> index in kept
    for (auto &s : snaps) {
        if (s.t < now - lim.keepSnapsSecs)
            continue;
        if (s.t >= now - lim.fineSnapsSecs) {
            kept.push_back(std::move(s));
            continue;
        }
        auto it = hottest.find(s.t / lim.coarseSecs);
        if (it == hottest.end()) {
            hottest.emplace(s.t / lim.coarseSecs, kept.size());
            kept.push_back(std::move(s));
        } else if (s.cpu > kept[it->second].cpu) {
            kept[it->second] = std::move(s);
        }
    }
    // the byte cap drops the oldest, down to three quarters so the next compaction is not one append away
    std::size_t total = 0;
    std::vector<std::size_t> sizes;
    for (const auto &s : kept) {
        sizes.push_back(toJson(s).size() + 1);
        total += sizes.back();
    }
    std::size_t drop = 0;
    while (total > lim.maxFileBytes * 3 / 4 && drop < kept.size())
        total -= sizes[drop++];
    kept.erase(kept.begin(), kept.begin() + std::ptrdiff_t(drop));
    return kept;
}

bool compactIfDue(const fs::path &dir, std::int64_t now, const Limits &lim) {
    const auto stamp = dir / kStamp;
    std::int64_t last = 0;
    {
        std::ifstream in(stamp);
        in >> last;
    }
    const bool big = sizeOf(dir / kBuckets) > lim.maxFileBytes || sizeOf(dir / kSnaps) > lim.maxFileBytes;
    if (!big && now - last < kCompactEverySecs)
        return false;
    constexpr std::int64_t kAll = std::numeric_limits<std::int64_t>::max();
    auto buckets = compact(readBuckets(dir, 0, kAll), now, lim);
    if (sizeOf(dir / kBuckets) > 0)
        rewrite(dir / kBuckets, buckets);
    auto snaps = compact(readSnapshots(dir, 0, kAll), now, lim);
    if (sizeOf(dir / kSnaps) > 0)
        rewrite(dir / kSnaps, snaps);
    std::ofstream(stamp, std::ios::trunc) << now << '\n';
    return true;
}

} // namespace hx::history
