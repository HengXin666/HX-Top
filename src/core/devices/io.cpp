// Disks from /sys/block and network interfaces from /sys/class/net; virtual ones (no backing device) are skipped
#include <algorithm>
#include <cmath>

#include "core/devices/devices.h"
#include "core/devices/sysfs.h"
#include "core/format.h"
#include "core/names.h"

namespace hx::devices {
namespace {

std::pair<double, double> rate(const std::optional<std::pair<std::chrono::steady_clock::time_point, std::pair<std::uint64_t, std::uint64_t>>> &prev,
                               std::chrono::steady_clock::time_point now, std::uint64_t a, std::uint64_t b) {
    if (!prev)
        return {0, 0};
    double dt = std::max(std::chrono::duration<double>(now - prev->first).count(), 0.001);
    return {double(a > prev->second.first ? a - prev->second.first : 0) / dt,
            double(b > prev->second.second ? b - prev->second.second : 0) / dt};
}

// "16.0 GT/s PCIe" and width 4 -> "PCIe 4.0 x4"
std::optional<std::string> pcieLink(const std::string &dev) {
    auto speed = sysfs::text(dev + "/current_link_speed");
    auto width = sysfs::text(dev + "/current_link_width");
    if (speed.empty() || width.empty())
        return std::nullopt;
    double gts = 0;
    try {
        gts = std::stod(speed);
    } catch (...) {
        return std::nullopt;
    }
    const char *gen = gts >= 64 ? "6.0" : gts >= 32 ? "5.0" : gts >= 16 ? "4.0" : gts >= 8 ? "3.0" : gts >= 5 ? "2.0" : "1.0";
    return "PCIe " + std::string(gen) + " x" + width;
}

} // namespace

std::vector<IoSample> Worker::disks(std::chrono::steady_clock::time_point now) {
    std::vector<IoSample> out;
    for (const auto &name : sysfs::list("/sys/block")) {
        auto dir = "/sys/block/" + name;
        if (!sysfs::exists(dir + "/device"))
            continue;
        auto statText = format::readFile(dir + "/stat");
        auto f = format::splitWs(statText);
        if (f.size() < 10)
            continue;
        auto n = [&](std::size_t i) { return std::stoull(std::string(f[i])); };
        std::uint64_t r = n(2) * 512, w = n(6) * 512, busy = n(9);
        auto it = prevIo_.find(dir);
        std::optional<std::pair<std::chrono::steady_clock::time_point, std::pair<std::uint64_t, std::uint64_t>>> prev;
        if (it != prevIo_.end())
            prev = std::pair{it->second.t, std::pair{it->second.a, it->second.b}};
        auto [a, b] = rate(prev, now, r, w);
        IoSample s;
        if (it != prevIo_.end()) {
            double ms = std::chrono::duration<double>(now - it->second.t).count() * 1000.0;
            s.busy = std::clamp(double(busy > it->second.busy ? busy - it->second.busy : 0) / std::max(ms, 1.0), 0.0, 1.0);
        }
        prevIo_[dir] = {now, r, w, busy};
        auto model = sysfs::text(dir + "/device/model");
        bool nvme = name.rfind("nvme", 0) == 0;
        auto devPath = sysfs::linkName(dir);
        std::string kind = nvme                                          ? "NVMe"
                           : name.rfind("mmcblk", 0) == 0                ? "eMMC"
                           : sysfs::text(dir + "/removable") == "1"      ? "可移动"
                           : sysfs::text(dir + "/queue/rotational") == "1" ? "HDD"
                                                                         : "SSD";
        auto size = sysfs::integer(dir + "/size");
        s.id = name;
        s.name = model.empty() ? name : names::disk(model);
        s.kind = kind;
        s.a = a;
        s.b = b;
        s.totalA = r;
        s.totalB = w;
        if (size)
            s.capacity = *size * 512;
        auto link = nvme ? pcieLink(dir + "/device/device") : std::nullopt;
        if (!link && kind == "SSD")
            link = std::string("SATA");
        s.info = info("drive-" + name, {{"型号", model.empty() ? std::nullopt : std::optional(model)},
                                         {"设备", "/dev/" + name},
                                         {"类型", kind},
                                         {"容量", s.capacity ? std::optional(format::bytes(*s.capacity)) : std::nullopt},
                                         {"接口", link}});
        out.push_back(std::move(s));
    }
    return out;
}

std::vector<IoSample> Worker::nics(std::chrono::steady_clock::time_point now) {
    std::vector<IoSample> out;
    for (const auto &iface : sysfs::list("/sys/class/net")) {
        auto dir = "/sys/class/net/" + iface;
        if (!sysfs::exists(dir + "/device"))
            continue;
        auto rx = sysfs::integer(dir + "/statistics/rx_bytes").value_or(0);
        auto tx = sysfs::integer(dir + "/statistics/tx_bytes").value_or(0);
        auto it = prevIo_.find(dir);
        std::optional<std::pair<std::chrono::steady_clock::time_point, std::pair<std::uint64_t, std::uint64_t>>> prev;
        if (it != prevIo_.end())
            prev = std::pair{it->second.t, std::pair{it->second.a, it->second.b}};
        auto [a, b] = rate(prev, now, rx, tx);
        prevIo_[dir] = {now, rx, tx, 0};
        bool wifi = sysfs::exists(dir + "/wireless") || sysfs::exists(dir + "/phy80211");
        std::string kind = wifi ? "Wi-Fi" : iface.rfind("ww", 0) == 0 ? "移动网络" : "以太网";
        auto pci = pciName(sysfs::text(dir + "/device/vendor"), sysfs::text(dir + "/device/device"));
        auto speed = sysfs::text(dir + "/speed");
        auto driver = sysfs::linkName(dir + "/device/driver");
        auto mac = sysfs::text(dir + "/address");
        IoSample s;
        s.id = iface;
        s.name = iface;
        s.kind = kind;
        s.a = a;
        s.b = b;
        s.totalA = rx;
        s.totalB = tx;
        s.info = info("network-" + iface,
                      {{"名称", pci.empty() ? iface : pci},
                       {"接口", iface},
                       {"类型", kind},
                       {"驱动", driver.empty() ? std::nullopt : std::optional(driver)},
                       {"速率", !speed.empty() && speed[0] != '-' ? std::optional(speed + " Mb/s") : std::nullopt},
                       {"硬件地址", mac.empty() ? std::nullopt : std::optional(mac)}});
        out.push_back(std::move(s));
    }
    return out;
}

} // namespace hx::devices
