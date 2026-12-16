#include "core/health.h"

#include <algorithm>
#include <array>
#include <cstdio>

#include "core/format.h"

namespace hx::health {

namespace {

constexpr double kNever = 1e300;
constexpr std::uint64_t kGiB = 1ull << 30;

// one row per Metric, in enum order
constexpr std::array<Threshold, 12> kTable{{
    {"coreBusy", 0.60, 0.90, kNever, false, Level::Critical},
    {"cpuBusy", 0.50, 0.80, 0.95, false, Level::High},
    {"cpuTemp", 75, 90, 98, false, Level::High},
    {"gpuBusy", 0.60, 0.90, kNever, false, Level::Critical},
    {"gpuTemp", 72, 83, 90, false, Level::High},
    {"vramUsed", 0.75, 0.90, 0.97, false, Level::High},
    {"memAvail", 0.25, 0.10, 0.05, true, Level::Elevated},
    {"swapOut", 1e6, 20e6, 100e6, false, Level::High},
    {"fsAvail", 0.20, 0.10, 0.03, true, Level::High},
    {"diskBusy", 0.50, 0.90, kNever, false, Level::Critical},
    {"battery", 0.30, 0.15, 0.07, true, Level::High},
    {"driveTemp", 55, 70, 80, false, Level::High},
}};

std::string fmt(const char *f, double a) {
    char buf[96];
    std::snprintf(buf, sizeof buf, f, a);
    return buf;
}

std::string fmt(const char *f, double a, double b) {
    char buf[96];
    std::snprintf(buf, sizeof buf, f, a, b);
    return buf;
}

std::string gb(double bytes) { return format::bytes(std::uint64_t(std::max(bytes, 0.0))); }

// the threshold the value crossed, for the "why" line
double crossed(Metric m, Level l) {
    const auto &t = threshold(m);
    return l == Level::Critical ? t.critical : l == Level::High ? t.high : t.elevated;
}

const char *severity(Level l) { return l == Level::Critical ? "危险线" : l == Level::High ? "警戒线" : "留意线"; }

struct Builder {
    Report r;
    void page(const std::string &id, Level l) {
        auto &cur = r.pages[id];
        cur = std::max(cur, l);
    }
    void add(Metric m, Level l, std::string pageId, std::string title, std::string why) {
        page(pageId, l);
        if (l >= threshold(m).findAt && l != Level::Normal)
            r.findings.push_back({l, std::move(pageId), std::move(title), std::move(why)});
    }
};

} // namespace

std::string_view key(Level l) {
    switch (l) {
    case Level::Normal: return "normal";
    case Level::Elevated: return "elevated";
    case Level::High: return "high";
    case Level::Critical: return "critical";
    }
    return "normal";
}

const Threshold &threshold(Metric m) { return kTable[std::size_t(m)]; }

Level classify(Metric m, double v) {
    const auto &t = threshold(m);
    auto past = [&](double limit) { return t.falling ? v <= limit : v >= limit; };
    if (past(t.critical))
        return Level::Critical;
    if (past(t.high))
        return Level::High;
    if (past(t.elevated))
        return Level::Elevated;
    return Level::Normal;
}

std::optional<Metric> metric(std::string_view k) {
    for (std::size_t i = 0; i < kTable.size(); ++i)
        if (kTable[i].key == k)
            return Metric(i);
    return std::nullopt;
}

Report assess(const devices::Devices &d, double cpuRecent) {
    Builder b;
    for (const char *id : {"cpu", "memory", "gpu", "disk", "storage", "network", "battery"})
        b.r.pages[id] = Level::Normal;

    if (d.cpu) {
        const double n = double(d.cpu->threads.size());
        auto l = classify(Metric::CpuBusy, cpuRecent);
        b.add(Metric::CpuBusy, l, "cpu", fmt("处理器很忙: %.1f / %.0f 核", cpuRecent * n, n),
              "最近 10 秒平均在忙的核超过" + std::string(severity(l)) +
                  fmt(" %.1f 核; 新开的程序会排队", crossed(Metric::CpuBusy, l) * n));
        if (d.cpu->temp) {
            auto lt = classify(Metric::CpuTemp, *d.cpu->temp);
            b.add(Metric::CpuTemp, lt, "cpu", fmt("处理器 %.0f °C", *d.cpu->temp),
                  "高于" + std::string(severity(lt)) + fmt(" %.0f °C, 再热会降频", crossed(Metric::CpuTemp, lt)));
        }
    }

    if (d.mem && d.mem->total) {
        const double total = double(d.mem->total), avail = double(d.mem->avail);
        auto l = classify(Metric::MemAvail, avail / total);
        b.add(Metric::MemAvail, l, "memory", "内存只剩 " + gb(avail) + " 可用",
              "共 " + gb(total) + ", 低于" + severity(l) + " " + gb(crossed(Metric::MemAvail, l) * total) +
                  "; 再少就会换出到交换, 程序变卡");
        auto ls = classify(Metric::SwapOut, d.mem->swapOutRate);
        b.add(Metric::SwapOut, ls, "memory", "正在换出到交换: 每秒 " + gb(d.mem->swapOutRate),
              "高于" + std::string(severity(ls)) + " " + gb(crossed(Metric::SwapOut, ls)) + "/s; 内存不够用了");
    }

    for (const auto &g : d.gpus) {
        if (g.asleep)
            continue;
        if (g.usage)
            b.page("gpu", classify(Metric::GpuBusy, *g.usage));
        if (g.temp) {
            auto l = classify(Metric::GpuTemp, *g.temp);
            b.add(Metric::GpuTemp, l, "gpu", fmt("显卡 %.0f °C", *g.temp),
                  "高于" + std::string(severity(l)) + fmt(" %.0f °C, 再热会降频", crossed(Metric::GpuTemp, l)));
        }
        if (g.vramUsed && g.vramTotal && *g.vramTotal) {
            const double used = double(*g.vramUsed), total = double(*g.vramTotal);
            auto l = classify(Metric::VramUsed, used / total);
            b.add(Metric::VramUsed, l, "gpu", "显存快满: " + gb(used) + " / " + gb(total),
                  "高于" + std::string(severity(l)) + " " + gb(crossed(Metric::VramUsed, l) * total) +
                      "; 满了以后程序会变慢或出错");
        }
    }

    for (const auto &x : d.disks)
        if (x.busy)
            b.page("disk", classify(Metric::DiskBusy, *x.busy));

    if (d.fs)
        for (const auto &f : *d.fs) {
            if (f.total < kGiB)
                continue;
            auto l = classify(Metric::FsAvail, double(f.avail) / double(f.total));
            // a big disk with plenty of room in absolute terms only earns a hint
            if (f.avail >= 50 * kGiB)
                l = std::min(l, Level::Elevated);
            b.add(Metric::FsAvail, l, "storage", f.mount + " 只剩 " + gb(double(f.avail)),
                  "共 " + gb(double(f.total)) + ", 低于" + severity(l) + " " +
                      gb(crossed(Metric::FsAvail, l) * double(f.total)) + "; 满了会写不进文件");
        }

    for (const auto &bat : d.bats) {
        if (bat.charging || !bat.charge || bat.state != "放电中")
            continue;
        auto l = classify(Metric::Battery, *bat.charge);
        std::string left = bat.energy ? fmt("%.1f Wh", *bat.energy) : fmt("%.0f%%", *bat.charge * 100);
        if (bat.energy && bat.power && *bat.power > 0.5)
            left += ", 约 " + format::hoursMin(*bat.energy / *bat.power);
        b.add(Metric::Battery, l, "battery", "电量低: 剩 " + left,
              bat.energyFull ? "低于" + std::string(severity(l)) +
                                   fmt(" %.1f Wh, 记得接电源", crossed(Metric::Battery, l) * *bat.energyFull)
                             : "记得接电源");
    }

    std::stable_sort(b.r.findings.begin(), b.r.findings.end(),
                     [](const Finding &x, const Finding &y) { return x.level > y.level; });
    return b.r;
}

} // namespace hx::health
