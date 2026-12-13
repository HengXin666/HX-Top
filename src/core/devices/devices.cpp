#include "core/devices/devices.h"

#include <algorithm>
#include <set>
#include <sys/utsname.h>
#include <thread>

#include "core/devices/sysfs.h"
#include "core/format.h"
#include "core/names.h"

namespace hx::devices {

using format::splitWs;

namespace {

constexpr const char *kNoValue = "驱动没有给出";

std::string fmt(const char *f, double v) {
    char buf[64];
    std::snprintf(buf, sizeof buf, f, v);
    return buf;
}

std::optional<double> cpuTemp() {
    for (const auto &h : sysfs::list("/sys/class/hwmon")) {
        auto dir = "/sys/class/hwmon/" + h;
        auto name = sysfs::text(dir + "/name");
        if (name == "coretemp" || name == "k10temp" || name == "zenpower" || name == "cpu_thermal")
            if (auto t = sysfs::number(dir + "/temp1_input"))
                return *t / 1000.0;
    }
    for (const auto &z : sysfs::list("/sys/class/thermal"))
        if (sysfs::text("/sys/class/thermal/" + z + "/type") == "x86_pkg_temp")
            if (auto t = sysfs::number("/sys/class/thermal/" + z + "/temp"))
                return *t / 1000.0;
    return std::nullopt;
}

} // namespace

Info Worker::info(const std::string &id, const std::vector<std::pair<std::string, std::optional<std::string>>> &kv) {
    if (auto it = infos_.find(id); it != infos_.end())
        return it->second;
    auto v = std::make_shared<std::vector<std::pair<std::string, std::string>>>();
    for (const auto &[k, val] : kv)
        v->emplace_back(k, val.value_or(kNoValue));
    infos_.emplace(id, v);
    return v;
}

CpuSample Worker::cpu() {
    CpuSample c;
    auto stat = format::readFile("/proc/stat");
    std::vector<std::pair<std::uint64_t, std::uint64_t>> now;
    std::string_view sv = stat;
    std::size_t pos = 0;
    while (pos < sv.size()) {
        auto end = sv.find('\n', pos);
        auto line = sv.substr(pos, end == std::string_view::npos ? std::string_view::npos : end - pos);
        pos = end == std::string_view::npos ? sv.size() : end + 1;
        if (!format::startsWith(line, "cpu") || line.size() < 4 || !std::isdigit((unsigned char)line[3]))
            continue;
        auto f = splitWs(line);
        std::uint64_t total = 0, idle = 0;
        for (std::size_t i = 1; i < f.size() && i <= 8; ++i) {
            auto v = std::stoull(std::string(f[i]));
            total += v;
            if (i == 4 || i == 5)
                idle += v;
        }
        now.emplace_back(idle, total);
    }
    for (std::size_t i = 0; i < now.size(); ++i) {
        double frac = 0;
        if (i < prevCpu_.size()) {
            auto dt = now[i].second > prevCpu_[i].second ? now[i].second - prevCpu_[i].second : 0;
            auto di = now[i].first > prevCpu_[i].first ? now[i].first - prevCpu_[i].first : 0;
            if (dt > 0)
                frac = std::clamp(1.0 - double(di) / double(dt), 0.0, 1.0);
        }
        c.threads.push_back(frac);
    }
    prevCpu_ = std::move(now);
    for (double t : c.threads)
        c.total += t;
    if (!c.threads.empty())
        c.total /= double(c.threads.size());
    double sum = 0;
    int n = 0;
    for (std::size_t i = 0; i < c.threads.size(); ++i)
        if (auto f = sysfs::number("/sys/devices/system/cpu/cpu" + std::to_string(i) + "/cpufreq/scaling_cur_freq")) {
            sum += *f * 1000.0;
            ++n;
        }
    if (n)
        c.ghz = sum / n / 1e9;
    c.temp = cpuTemp();
    auto loadText = format::readFile("/proc/loadavg");
    auto l = splitWs(loadText);
    if (l.size() >= 3) {
        c.load1 = std::stod(std::string(l[0]));
        c.load5 = std::stod(std::string(l[1]));
        c.load15 = std::stod(std::string(l[2]));
    }
    c.name = cpuName_;
    c.info = infos_["cpu"];
    return c;
}

std::optional<MemSample> Worker::mem() {
    auto text = format::readFile("/proc/meminfo");
    if (text.empty())
        return std::nullopt;
    MemSample m;
    std::string_view sv = text;
    std::size_t pos = 0;
    while (pos < sv.size()) {
        auto end = sv.find('\n', pos);
        auto f = splitWs(sv.substr(pos, end == std::string_view::npos ? std::string_view::npos : end - pos));
        pos = end == std::string_view::npos ? sv.size() : end + 1;
        if (f.size() < 2)
            continue;
        auto v = std::stoull(std::string(f[1])) * 1024;
        if (f[0] == "MemTotal:")
            m.total = v;
        else if (f[0] == "MemAvailable:")
            m.avail = v;
        else if (f[0] == "SwapTotal:")
            m.swapTotal = v;
        else if (f[0] == "SwapFree:")
            m.swapFree = v;
        else if (f[0] == "Cached:")
            m.cached = v;
    }
    auto vm = format::readFile("/proc/vmstat");
    auto at = vm.find("\npswpout ");
    if (at != std::string::npos) {
        auto pages = std::stoull(vm.substr(at + 9, vm.find('\n', at + 9) - at - 9));
        auto t = std::chrono::steady_clock::now();
        if (prevSwapOut_) {
            double dt = std::chrono::duration<double>(t - prevSwapOut_->first).count();
            if (dt > 0 && pages >= prevSwapOut_->second)
                m.swapOutRate = double(pages - prevSwapOut_->second) * 4096.0 / dt;
        }
        prevSwapOut_ = std::pair{t, pages};
    }
    return m;
}

std::vector<BatSample> Worker::bats() {
    std::vector<BatSample> out;
    for (const auto &id : sysfs::list("/sys/class/power_supply")) {
        auto dir = "/sys/class/power_supply/" + id;
        if (sysfs::text(dir + "/type") != "Battery")
            continue;
        BatSample b;
        b.id = id;
        auto maker = sysfs::text(dir + "/manufacturer"), model = sysfs::text(dir + "/model_name");
        b.name = maker.empty() && model.empty() ? id : format::trim(maker + " " + model).data();
        if (auto c = sysfs::number(dir + "/capacity"))
            b.charge = *c / 100.0;
        auto v = sysfs::number(dir + "/voltage_now");
        if (auto p = sysfs::number(dir + "/power_now"))
            b.power = *p / 1e6;
        else if (auto i = sysfs::number(dir + "/current_now"); i && v)
            b.power = *i * *v / 1e12;
        auto read = [&](const std::string &which) -> std::optional<double> {
            if (auto e = sysfs::number(dir + "/energy_" + which))
                return *e / 1e6;
            auto c = sysfs::number(dir + "/charge_" + which);
            auto volt = sysfs::number(dir + "/voltage_min_design");
            if (!volt)
                volt = v;
            if (c && volt)
                return *c * *volt / 1e12;
            return std::nullopt;
        };
        b.energy = read("now");
        b.energyFull = read("full");
        auto design = read("full_design");
        if (b.energyFull && design && *design > 0)
            b.health = *b.energyFull / *design;
        static const std::map<std::string, std::string> states = {
            {"Charging", "充电中"}, {"Discharging", "放电中"}, {"Full", "已充满"}, {"Not charging", "未充电"}};
        auto st = sysfs::text(dir + "/status");
        b.state = states.contains(st) ? states.at(st) : (st.empty() ? std::string("未知") : st);
        b.charging = st == "Charging" || st == "Full";
        auto cycles = sysfs::integer(dir + "/cycle_count");
        b.info = info("battery-" + id,
                      {{"厂商", maker.empty() ? std::nullopt : std::optional(maker)},
                       {"型号", model.empty() ? std::nullopt : std::optional(model)},
                       {"技术", sysfs::text(dir + "/technology")},
                       {"设计容量", design ? std::optional(fmt("%.1f Wh", *design)) : std::nullopt},
                       {"循环次数", cycles ? std::optional(std::to_string(*cycles)) : std::nullopt}});
        out.push_back(std::move(b));
    }
    return out;
}

Devices Worker::sample() {
    auto now = std::chrono::steady_clock::now();
    Devices d;
    if (on_.cpu)
        d.cpu = cpu();
    if (on_.mem)
        d.mem = mem();
    for (auto &g : gpus_)
        d.gpus.push_back(gpu(g));
    if (on_.disk)
        d.disks = disks(now);
    if (on_.net)
        d.nics = nics(now);
    if (on_.bat)
        d.bats = bats();
    if (!fsAt_ || now - *fsAt_ >= std::chrono::seconds(30)) {
        fs_ = std::make_shared<std::vector<storage::Filesystem>>(storage::listFilesystems());
        fsAt_ = now;
    }
    d.fs = fs_;
    return d;
}

} // namespace hx::devices
