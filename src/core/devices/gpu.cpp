// GPUs from /sys/class/drm (AMD and Intel through sysfs and hwmon), NVIDIA through NVML loaded at run time
#include <chrono>
#include <dlfcn.h>
#include <set>
#include <sys/utsname.h>
#include <thread>

#include "core/devices/devices.h"
#include "core/devices/sysfs.h"
#include "core/format.h"
#include "core/names.h"

namespace hx::devices {

namespace {

std::string fmt(const char *f, double v) {
    char buf[64];
    std::snprintf(buf, sizeof buf, f, v);
    return buf;
}

std::string uevent(const std::string &path, const std::string &key) {
    auto text = format::readFile(path);
    auto at = text.find(key + "=");
    if (at == std::string::npos)
        return {};
    auto end = text.find('\n', at);
    return text.substr(at + key.size() + 1, end == std::string::npos ? std::string::npos : end - at - key.size() - 1);
}

double monotonicSecs() {
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

} // namespace

// The few NVML calls we need, resolved with dlopen so the program runs without the NVIDIA driver
class Nvml {
public:
    using Device = void *;
    struct Util {
        unsigned gpu, memory;
    };
    struct Mem {
        unsigned long long total, free, used;
    };

    Nvml() {
        lib_ = ::dlopen("libnvidia-ml.so.1", RTLD_LAZY | RTLD_LOCAL);
        if (!lib_)
            return;
        auto sym = [&](const char *n) { return ::dlsym(lib_, n); };
        init_ = reinterpret_cast<int (*)()>(sym("nvmlInit_v2"));
        shutdown_ = reinterpret_cast<int (*)()>(sym("nvmlShutdown"));
        byBus_ = reinterpret_cast<int (*)(const char *, Device *)>(sym("nvmlDeviceGetHandleByPciBusId_v2"));
        name_ = reinterpret_cast<int (*)(Device, char *, unsigned)>(sym("nvmlDeviceGetName"));
        util_ = reinterpret_cast<int (*)(Device, Util *)>(sym("nvmlDeviceGetUtilizationRates"));
        mem_ = reinterpret_cast<int (*)(Device, Mem *)>(sym("nvmlDeviceGetMemoryInfo"));
        temp_ = reinterpret_cast<int (*)(Device, int, unsigned *)>(sym("nvmlDeviceGetTemperature"));
        power_ = reinterpret_cast<int (*)(Device, unsigned *)>(sym("nvmlDeviceGetPowerUsage"));
        limit_ = reinterpret_cast<int (*)(Device, unsigned *)>(sym("nvmlDeviceGetEnforcedPowerLimit"));
        clock_ = reinterpret_cast<int (*)(Device, int, unsigned *)>(sym("nvmlDeviceGetClockInfo"));
        enc_ = reinterpret_cast<int (*)(Device, unsigned *, unsigned *)>(sym("nvmlDeviceGetEncoderUtilization"));
        dec_ = reinterpret_cast<int (*)(Device, unsigned *, unsigned *)>(sym("nvmlDeviceGetDecoderUtilization"));
        ok_ = init_ && byBus_ && init_() == 0;
    }
    ~Nvml() {
        if (ok_ && shutdown_)
            shutdown_();
        if (lib_)
            ::dlclose(lib_);
    }
    bool ok() const { return ok_; }
    Device device(const std::string &slot) {
        Device d = nullptr;
        return ok_ && byBus_(slot.c_str(), &d) == 0 ? d : nullptr;
    }
    std::optional<std::string> name(Device d) {
        char buf[96];
        if (name_ && name_(d, buf, sizeof buf) == 0)
            return std::string(buf);
        return std::nullopt;
    }
    std::optional<Util> util(Device d) {
        Util u{};
        return util_ && util_(d, &u) == 0 ? std::optional(u) : std::nullopt;
    }
    std::optional<Mem> mem(Device d) {
        Mem m{};
        return mem_ && mem_(d, &m) == 0 ? std::optional(m) : std::nullopt;
    }
    std::optional<double> uint(int (*f)(Device, unsigned *), Device d) {
        unsigned v = 0;
        return f && f(d, &v) == 0 ? std::optional(double(v)) : std::nullopt;
    }
    std::optional<double> temp(Device d) {
        unsigned v = 0;
        return temp_ && temp_(d, 0, &v) == 0 ? std::optional(double(v)) : std::nullopt;
    }
    std::optional<double> clock(Device d, int which) {
        unsigned v = 0;
        return clock_ && clock_(d, which, &v) == 0 ? std::optional(double(v) * 1e6) : std::nullopt;
    }
    std::optional<double> engine(int (*f)(Device, unsigned *, unsigned *), Device d) {
        unsigned v = 0, period = 0;
        return f && f(d, &v, &period) == 0 ? std::optional(double(v) / 100.0) : std::nullopt;
    }
    int (*power_)(Device, unsigned *) = nullptr;
    int (*limit_)(Device, unsigned *) = nullptr;
    int (*enc_)(Device, unsigned *, unsigned *) = nullptr;
    int (*dec_)(Device, unsigned *, unsigned *) = nullptr;

private:
    void *lib_ = nullptr;
    bool ok_ = false;
    int (*init_)() = nullptr;
    int (*shutdown_)() = nullptr;
    int (*byBus_)(const char *, Device *) = nullptr;
    int (*name_)(Device, char *, unsigned) = nullptr;
    int (*util_)(Device, Util *) = nullptr;
    int (*mem_)(Device, Mem *) = nullptr;
    int (*temp_)(Device, int, unsigned *) = nullptr;
    int (*clock_)(Device, int, unsigned *) = nullptr;
};

Worker::Worker(Enabled on) : on_(on) {
    auto cpuinfo = format::readFile("/proc/cpuinfo");
    auto field = [&](const std::string &k) -> std::optional<std::string> {
        auto at = cpuinfo.find("\n" + k);
        if (at == std::string::npos && cpuinfo.rfind(k, 0) == 0)
            at = 0;
        else if (at != std::string::npos)
            ++at;
        else
            return std::nullopt;
        auto colon = cpuinfo.find(':', at);
        auto end = cpuinfo.find('\n', at);
        if (colon == std::string::npos || colon > end)
            return std::nullopt;
        return std::string(format::trim(std::string_view(cpuinfo).substr(colon + 1, end - colon - 1)));
    };
    auto model = field("model name");
    auto cpus = sysfs::list("/sys/devices/system/cpu");
    std::set<std::string> packages, cores;
    int logical = 0;
    for (const auto &c : cpus) {
        if (c.rfind("cpu", 0) != 0 || c.size() < 4 || !std::isdigit((unsigned char)c[3]))
            continue;
        ++logical;
        auto topo = "/sys/devices/system/cpu/" + c + "/topology/";
        auto pkg = sysfs::text(topo + "physical_package_id");
        packages.insert(pkg);
        cores.insert(pkg + ":" + sysfs::text(topo + "core_id"));
    }
    utsname u{};
    ::uname(&u);
    std::optional<std::string> virt;
    if (cpuinfo.find(" vmx") != std::string::npos)
        virt = "VT-x";
    else if (cpuinfo.find(" svm") != std::string::npos)
        virt = "AMD-V";
    auto maxKhz = sysfs::number("/sys/devices/system/cpu/cpu0/cpufreq/cpuinfo_max_freq");
    info("cpu", {{"型号", model},
                 {"架构", std::string(u.machine)},
                 {"逻辑核心", std::to_string(logical)},
                 {"物理核心", cores.empty() ? std::nullopt : std::optional(std::to_string(cores.size()))},
                 {"插槽", packages.empty() ? std::nullopt : std::optional(std::to_string(packages.size()))},
                 {"虚拟化", virt},
                 {"最高频率", maxKhz ? std::optional(fmt("%.2f GHz", *maxKhz / 1e6)) : std::nullopt}});
    cpuName_ = names::cpu(model.value_or(""));

    if (!on_.gpu)
        return;
    for (const auto &card : sysfs::list("/sys/class/drm")) {
        if (card.rfind("card", 0) != 0 || card.size() != 5 || !std::isdigit((unsigned char)card[4]))
            continue;
        GpuCard g;
        g.sysfs = "/sys/class/drm/" + card;
        auto dev = g.sysfs + "/device";
        g.driver = uevent(dev + "/uevent", "DRIVER");
        g.slot = uevent(dev + "/uevent", "PCI_SLOT_NAME");
        if (g.driver.empty() || g.slot.empty())
            continue;
        g.vendor = sysfs::text(dev + "/vendor");
        g.device = sysfs::text(dev + "/device");
        auto hw = sysfs::list(dev + "/hwmon");
        if (!hw.empty())
            g.hwmon = dev + "/hwmon/" + hw.front();
        if (g.driver == "nvidia" && !nvml_)
            nvml_ = std::make_unique<Nvml>();
        gpus_.push_back(std::move(g));
    }
}

Worker::~Worker() = default;

GpuSample Worker::gpu(GpuCard &g) {
    GpuSample s;
    s.id = g.slot;
    auto dev = g.sysfs + "/device";
    auto num = [&](const std::string &p) { return sysfs::number(p); };
    std::string full;
    std::optional<double> cap;
    // a runtime-suspended card stays asleep: reading it through NVML or hwmon would wake it up
    s.asleep = sysfs::text(dev + "/power/runtime_status") == "suspended";
    if (g.driver == "nvidia" && nvml_ && nvml_->ok()) {
        if (!s.asleep)
            if (auto d = nvml_->device(g.slot)) {
                full = nvml_->name(d).value_or("");
                if (auto u = nvml_->util(d))
                    s.usage = u->gpu / 100.0;
                if (auto m = nvml_->mem(d)) {
                    s.vramUsed = m->used;
                    s.vramTotal = m->total;
                }
                s.temp = nvml_->temp(d);
                if (auto p = nvml_->uint(nvml_->power_, d))
                    s.power = *p / 1000.0;
                if (auto l = nvml_->uint(nvml_->limit_, d))
                    cap = *l / 1000.0;
                s.clock = nvml_->clock(d, 0);
                s.vramClock = nvml_->clock(d, 2);
                s.encode = nvml_->engine(nvml_->enc_, d);
                s.decode = nvml_->engine(nvml_->dec_, d);
            }
    } else if (!s.asleep) {
        if (auto b = num(dev + "/gpu_busy_percent"))
            s.usage = std::clamp(*b / 100.0, 0.0, 1.0);
        if (auto u = sysfs::integer(dev + "/mem_info_vram_used"))
            s.vramUsed = *u;
        if (auto t = sysfs::integer(dev + "/mem_info_vram_total"))
            s.vramTotal = *t;
        if (!g.hwmon.empty()) {
            if (auto t = num(g.hwmon + (g.driver == "xe" ? "/temp2_input" : "/temp1_input")))
                s.temp = *t / 1000.0;
            if (g.driver == "i915" || g.driver == "xe") {
                auto e = sysfs::integer(g.hwmon + "/energy1_input");
                if (!e)
                    e = sysfs::integer(g.hwmon + "/energy2_input");
                if (e) {
                    double t = monotonicSecs();
                    if (g.lastEnergyAt > 0 && *e >= g.lastEnergy && t > g.lastEnergyAt)
                        s.power = double(*e - g.lastEnergy) / 1e6 / (t - g.lastEnergyAt);
                    g.lastEnergy = *e;
                    g.lastEnergyAt = t;
                }
            } else {
                auto p = num(g.hwmon + "/power1_average");
                if (!p)
                    p = num(g.hwmon + "/power1_input");
                if (p)
                    s.power = *p / 1e6;
                if (auto f = num(g.hwmon + "/freq1_input"))
                    s.clock = *f;
                if (auto f = num(g.hwmon + "/freq2_input"))
                    s.vramClock = *f;
            }
            if (auto c = num(g.hwmon + "/power1_cap"))
                cap = *c / 1e6;
        }
        if (g.driver == "i915")
            if (auto f = num(g.sysfs + "/gt_cur_freq_mhz"))
                s.clock = *f * 1e6;
        if (g.driver == "xe")
            if (auto f = num(dev + "/tile0/gt0/freq0/cur_freq"))
                s.clock = *f * 1e6;
    }
    if (!full.empty())
        g.name = full;
    if (g.name.empty()) {
        // pci.ids names read "AD104M [GeForce RTX 4080 Max-Q / Mobile]"; the bracket is the marketing name
        auto pci = pciName(g.vendor, g.device);
        auto open = pci.find('['), close = pci.rfind(']');
        g.name = open != std::string::npos && close > open ? pci.substr(open + 1, close - open - 1) : pci;
        if (g.name.empty())
            g.name = "显卡";
        g.provisional = g.driver == "nvidia";
    } else if (!full.empty()) {
        g.provisional = false;
    }
    s.name = names::gpu(g.name);
    std::vector<std::pair<std::string, std::optional<std::string>>> kv{
        {"名称", g.name},
        {"驱动", g.driver},
        {"显存总量", s.vramTotal ? std::optional(format::bytes(*s.vramTotal)) : std::nullopt},
        {"功耗上限", cap ? std::optional(fmt("%.0f W", *cap)) : std::nullopt},
        {"位置", g.slot}};
    if (g.provisional) {
        // a sleeping NVIDIA card has not told us its details yet; ask again when it wakes
        auto v = std::make_shared<std::vector<std::pair<std::string, std::string>>>();
        for (auto &[k, val] : kv)
            v->emplace_back(k, val.value_or("显卡在休眠, 唤醒后再读"));
        s.info = v;
    } else {
        s.info = info("gpu-" + g.slot, kv);
    }
    return s;
}

} // namespace hx::devices
