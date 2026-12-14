// Device sampling for the GUI: CPU, memory, GPUs, disks, network and batteries as plain numbers; rates are worked
// out here so the GUI thread only stores and draws them
#pragma once

#include <chrono>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "core/storage/mounts.h"

namespace hx::devices {

using Info = std::shared_ptr<const std::vector<std::pair<std::string, std::string>>>;

struct CpuSample {
    double total = 0;            // fraction of all threads busy
    std::vector<double> threads; // fraction per thread
    std::optional<double> temp, ghz;
    double load1 = 0, load5 = 0, load15 = 0;
    std::string name;
    Info info;
};

struct MemSample {
    std::uint64_t total = 0, avail = 0, swapTotal = 0, swapFree = 0, cached = 0;
    // bytes per second written to swap since the previous sample
    double swapOutRate = 0;
    std::uint64_t used() const { return total > avail ? total - avail : 0; }
    std::uint64_t swapUsed() const { return swapTotal > swapFree ? swapTotal - swapFree : 0; }
};

struct GpuSample {
    std::string id, name;
    std::optional<double> usage;
    std::optional<std::uint64_t> vramUsed, vramTotal;
    std::optional<double> temp, power, clock, vramClock, encode, decode;
    // the driver put the card to sleep; nothing is read so it stays asleep
    bool asleep = false;
    Info info;
};

// a disk or a network interface: a is read or download, b write or upload, in bytes per second
struct IoSample {
    std::string id, name, kind;
    double a = 0, b = 0;
    std::uint64_t totalA = 0, totalB = 0;
    std::optional<double> busy; // fraction of time the disk was busy
    std::optional<std::uint64_t> capacity;
    Info info;
};

struct BatSample {
    std::string id, name;
    std::optional<double> charge, power, health;
    // Wh left and Wh when full
    std::optional<double> energy, energyFull;
    std::string state;
    bool charging = false;
    Info info;
};

struct Devices {
    std::optional<CpuSample> cpu;
    std::optional<MemSample> mem;
    std::vector<GpuSample> gpus;
    std::vector<IoSample> disks, nics;
    std::vector<BatSample> bats;
    std::shared_ptr<const std::vector<storage::Filesystem>> fs;
};

struct Enabled {
    bool cpu = true, mem = true, gpu = true, disk = true, net = true, bat = true;
};

class Nvml;

class Worker {
public:
    explicit Worker(Enabled on = {});
    ~Worker();
    Devices sample();

private:
    struct IoPrev {
        std::chrono::steady_clock::time_point t;
        std::uint64_t a, b, busy;
    };
    struct GpuCard {
        std::string sysfs, slot, driver, vendor, device, hwmon;
        std::string name;
        bool provisional = false;
        std::uint64_t lastEnergy = 0;
        double lastEnergyAt = 0;
    };
    CpuSample cpu();
    std::optional<MemSample> mem();
    GpuSample gpu(GpuCard &g);
    std::vector<IoSample> disks(std::chrono::steady_clock::time_point now);
    std::vector<IoSample> nics(std::chrono::steady_clock::time_point now);
    std::vector<BatSample> bats();
    Info info(const std::string &id, const std::vector<std::pair<std::string, std::optional<std::string>>> &kv);

    Enabled on_;
    std::vector<std::pair<std::uint64_t, std::uint64_t>> prevCpu_;
    std::map<std::string, IoPrev> prevIo_;
    std::optional<std::pair<std::chrono::steady_clock::time_point, std::uint64_t>> prevSwapOut_;
    std::map<std::string, Info> infos_;
    std::vector<GpuCard> gpus_;
    std::unique_ptr<Nvml> nvml_;
    std::string cpuName_;
    std::shared_ptr<const std::vector<storage::Filesystem>> fs_;
    std::optional<std::chrono::steady_clock::time_point> fsAt_;
};

// "8086", "a788" -> "Raptor Lake-S UHD Graphics" from the system's pci.ids; empty when unknown
std::string pciName(const std::string &vendor, const std::string &device);

} // namespace hx::devices
