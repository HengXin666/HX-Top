// Semantic levels for live values (one threshold table) and the device findings the overview and sidebar show
#pragma once

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/devices/devices.h"

namespace hx::health {

enum class Level { Normal, Elevated, High, Critical };
std::string_view key(Level l);

enum class Metric {
    CoreBusy,  // one thread, fraction busy
    CpuBusy,   // all threads, fraction busy over the last 10 s
    CpuTemp,   // °C
    GpuBusy,   // fraction
    GpuTemp,   // °C
    VramUsed,  // fraction of VRAM
    MemAvail,  // fraction of RAM still available
    SwapOut,   // bytes per second written to swap
    FsAvail,   // fraction of a filesystem still free
    DiskBusy,  // fraction of time a disk was busy
    Battery,   // charge fraction while discharging
    DriveTemp, // °C
};

// `falling`: smaller is worse; `findAt`: the level from which the overview lists it as a finding
struct Threshold {
    std::string_view key;
    double elevated, high, critical;
    bool falling;
    Level findAt;
};

const Threshold &threshold(Metric m);
Level classify(Metric m, double v);
std::optional<Metric> metric(std::string_view key);

struct Finding {
    Level level = Level::Normal;
    std::string page;  // the page that explains it
    std::string title; // what, with the measured value
    std::string why;   // the threshold it crossed and what it means
};

struct Report {
    std::vector<Finding> findings;      // worst first
    std::map<std::string, Level> pages; // worst level per page id, every device page present
};

// cpuRecent: mean busy fraction of all threads over the last 10 s
Report assess(const devices::Devices &d, double cpuRecent);

} // namespace hx::health
