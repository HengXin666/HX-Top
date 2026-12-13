// Device names from the system's pci.ids, read once on first use
#include <fstream>
#include <mutex>
#include <string>
#include <unordered_map>

#include "core/devices/devices.h"

namespace hx::devices {

std::string pciName(const std::string &vendorIn, const std::string &deviceIn) {
    auto norm = [](std::string s) {
        if (s.rfind("0x", 0) == 0)
            s = s.substr(2);
        for (auto &c : s)
            c = char(std::tolower((unsigned char)c));
        return s;
    };
    auto vendor = norm(vendorIn), device = norm(deviceIn);
    static std::mutex mu;
    static std::unordered_map<std::string, std::string> cache;
    std::lock_guard lk(mu);
    auto key = vendor + ":" + device;
    if (auto it = cache.find(key); it != cache.end())
        return it->second;
    std::string found;
    for (const char *path : {"/usr/share/hwdata/pci.ids", "/usr/share/misc/pci.ids", "/usr/share/pci.ids"}) {
        std::ifstream f(path);
        if (!f)
            continue;
        std::string line;
        bool inVendor = false;
        while (std::getline(f, line)) {
            if (line.empty() || line[0] == '#')
                continue;
            if (line[0] != '\t') {
                if (inVendor)
                    break;
                inVendor = line.rfind(vendor + "  ", 0) == 0;
            } else if (inVendor && line.size() > 1 && line[1] != '\t' && line.compare(1, device.size(), device) == 0 &&
                       line.compare(1 + device.size(), 2, "  ") == 0) {
                found = line.substr(3 + device.size());
                break;
            }
        }
        break;
    }
    cache.emplace(key, found);
    return found;
}

} // namespace hx::devices
