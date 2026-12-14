#include "core/storage/mounts.h"

#include <algorithm>
#include <sys/statvfs.h>

#include "core/format.h"
#include "core/json.h"
#include "core/paths.h"

namespace hx::storage {
namespace {

// disk-backed filesystem types; pseudo filesystems (proc, tmpfs, overlay, squashfs...) are left out
constexpr std::string_view kReal[] = {"ext2",  "ext3", "ext4",     "btrfs", "xfs",      "vfat", "exfat",
                                      "ntfs",  "ntfs3", "fuseblk", "f2fs",  "zfs",      "bcachefs", "jfs",
                                      "reiserfs", "hfsplus"};

// /proc/mounts writes space, tab, newline and backslash as octal escapes
std::string unescape(std::string_view s) {
    std::string out;
    for (std::size_t i = 0; i < s.size();) {
        if (s[i] == '\\' && i + 3 < s.size() && std::isdigit((unsigned char)s[i + 1]) &&
            std::isdigit((unsigned char)s[i + 2]) && std::isdigit((unsigned char)s[i + 3])) {
            out += char((s[i + 1] - '0') * 64 + (s[i + 2] - '0') * 8 + (s[i + 3] - '0'));
            i += 4;
        } else {
            out += s[i++];
        }
    }
    return format::lossy(out);
}

} // namespace

bool Filesystem::isSystem() const {
    if (mount == "/")
        return true;
    for (std::string_view s : {"/boot", "/efi", "/home", "/usr", "/var", "/opt", "/nix"})
        if (mount == s || format::startsWith(mount, std::string(s) + "/"))
            return true;
    return false;
}

void Filesystem::write(json::Writer &w) const {
    w.beginObject()
        .field("device", device)
        .field("mount", mount)
        .field("fs_type", fsType)
        .field("total", total)
        .field("used", used)
        .field("avail", avail)
        .endObject();
}

void writeFilesystems(json::Writer &w, const std::vector<Filesystem> &list) {
    w.beginArray();
    for (const auto &f : list)
        f.write(w);
    w.endArray();
}

const Filesystem *containing(const std::vector<Filesystem> &list, const std::string &path) {
    const Filesystem *best = nullptr;
    for (const auto &f : list)
        if (paths::startsWith(path, f.mount) && (!best || f.mount.size() > best->mount.size()))
            best = &f;
    return best;
}

std::optional<StatVfs> statvfs(const std::string &path) {
    struct statvfs st;
    if (::statvfs(path.c_str(), &st) != 0)
        return std::nullopt;
    std::uint64_t fr = st.f_frsize;
    std::uint64_t total = std::uint64_t(st.f_blocks) * fr;
    std::uint64_t used = (st.f_blocks > st.f_bfree ? st.f_blocks - st.f_bfree : 0) * fr;
    return StatVfs{total, used, std::uint64_t(st.f_bavail) * fr};
}

std::vector<std::tuple<std::string, std::string, std::string>> parseMounts(const std::string &text) {
    std::vector<std::tuple<std::string, std::string, std::string>> out;
    std::string_view sv = text;
    std::size_t pos = 0;
    while (pos < sv.size()) {
        auto end = sv.find('\n', pos);
        auto f = format::splitWs(sv.substr(pos, end == std::string_view::npos ? std::string_view::npos : end - pos));
        pos = end == std::string_view::npos ? sv.size() : end + 1;
        if (f.size() < 3 || std::find(std::begin(kReal), std::end(kReal), f[2]) == std::end(kReal))
            continue;
        auto dev = unescape(f[0]), mnt = unescape(f[1]);
        auto it = std::find_if(out.begin(), out.end(), [&](const auto &e) { return std::get<0>(e) == dev; });
        if (it == out.end())
            out.emplace_back(dev, mnt, std::string(f[2]));
        else if (mnt.size() < std::get<1>(*it).size())
            std::get<1>(*it) = mnt;
    }
    return out;
}

std::vector<Filesystem> listFilesystems() {
    std::vector<Filesystem> out;
    for (auto &[dev, mnt, fs] : parseMounts(format::readFile("/proc/self/mounts"))) {
        auto st = statvfs(mnt);
        if (!st || st->total == 0)
            continue;
        out.push_back({dev, mnt, fs, st->total, st->used, st->avail});
    }
    std::sort(out.begin(), out.end(), [](const auto &a, const auto &b) { return a.mount < b.mount; });
    return out;
}

std::optional<double> deviceUsedFraction(const std::vector<Filesystem> &fs, const std::string &blockDevice) {
    std::uint64_t total = 0, used = 0;
    for (const auto &f : fs)
        if (format::startsWith(f.device, "/dev/") && format::startsWith(std::string_view(f.device).substr(5), blockDevice)) {
            total += f.total;
            used += f.used;
        }
    if (total == 0)
        return std::nullopt;
    return double(used) / double(total);
}

} // namespace hx::storage
