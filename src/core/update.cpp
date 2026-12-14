#include "core/update.h"

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cstring>
#include <ctime>
#include <map>
#include <unistd.h>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <sys/stat.h>
#include <thread>
#include <vector>

#include "core/format.h"
#include "core/json.h"
#include "core/paths.h"
#include "core/run.h"

namespace hx::update {
namespace {

constexpr std::uint64_t kDaySecs = 24 * 60 * 60;

std::vector<std::uint64_t> parts(std::string_view v) {
    v = format::trim(v);
    while (!v.empty() && v.front() == 'v')
        v.remove_prefix(1);
    v = v.substr(0, v.find_first_of("-+"));
    std::vector<std::uint64_t> out;
    std::size_t pos = 0;
    while (true) {
        auto dot = v.find('.', pos);
        auto p = v.substr(pos, dot == std::string_view::npos ? std::string_view::npos : dot - pos);
        std::uint64_t n = 0;
        bool ok = !p.empty() && std::all_of(p.begin(), p.end(), [](char c) { return c >= '0' && c <= '9'; });
        if (ok)
            for (char c : p)
                n = n * 10 + std::uint64_t(c - '0');
        out.push_back(ok ? n : 0);
        if (dot == std::string_view::npos)
            break;
        pos = dot + 1;
    }
    return out;
}

// a host program run without the AppImage's bundled library path
std::map<std::string, std::string> hostEnv() {
    const char *dir = std::getenv("APPDIR");
    const char *paths = std::getenv("LD_LIBRARY_PATH");
    if (!dir || !paths)
        return {};
    std::string kept;
    std::string_view sv = paths;
    std::size_t pos = 0;
    while (true) {
        auto c = sv.find(':', pos);
        auto p = sv.substr(pos, c == std::string_view::npos ? std::string_view::npos : c - pos);
        if (!format::startsWith(p, dir)) {
            if (!kept.empty())
                kept += ':';
            kept += p;
        }
        if (c == std::string_view::npos)
            break;
        pos = c + 1;
    }
    return {{"LD_LIBRARY_PATH", kept}};
}

std::string curl(std::vector<std::string> args) {
    args.insert(args.begin(), {"curl", "-sSfL", "--max-time", "20"});
    auto r = run::capture(args, hostEnv());
    if (r.status == -1 && r.out.empty() && !r.err.empty() && r.err.find("curl:") == std::string::npos)
        throw std::runtime_error("运行 curl 失败: " + r.err);
    if (!r.ok())
        throw std::runtime_error(std::string(format::trim(r.err)));
    return r.out;
}

// the latest release tag; HX_TOP_RELEASES=file:///dir reads it from dir/latest instead (tests)
std::string latestTag(const std::string &base) {
    if (format::startsWith(base, "file://")) {
        auto p = paths::join(base.substr(7), "latest");
        std::ifstream f(p);
        if (!f)
            throw std::runtime_error("No such file or directory (os error 2)");
        std::string t((std::istreambuf_iterator<char>(f)), {});
        return std::string(format::trim(t));
    }
    auto url = curl({"-o", "/dev/null", "-w", "%{url_effective}", base + "/latest"});
    auto tag = tagFromRedirect(url);
    if (!tag)
        throw std::runtime_error("还没有发布版本");
    return *tag;
}

// an AppImage is an ELF with "AI" 2 at byte 8
bool looksLikeAppImage(const std::string &path) {
    std::ifstream f(path, std::ios::binary);
    char h[11];
    if (!f.read(h, 11))
        return false;
    return std::string_view(h, 4) == "\x7f" "ELF" && std::string_view(h + 8, 3) == std::string_view("AI\x02", 3);
}

std::uint64_t fileSize(const std::string &p) {
    struct stat st;
    return ::stat(p.c_str(), &st) == 0 ? std::uint64_t(st.st_size) : 0;
}

std::string statePath() {
    const char *x = std::getenv("XDG_CONFIG_HOME");
    std::string base = x ? x : (std::getenv("HOME") ? paths::join(std::getenv("HOME"), ".config") : std::string());
    return paths::join(base, "hx-top/update");
}

} // namespace

Install Install::detect() {
    if (const char *p = std::getenv("APPIMAGE")) {
        struct stat st;
        if (::stat(p, &st) == 0 && S_ISREG(st.st_mode))
            return {AppImage, p};
    }
    struct stat st;
    if (std::getenv("FLATPAK_ID") || ::stat("/.flatpak-info", &st) == 0)
        return {Flatpak, {}};
    return {Package, {}};
}

std::string_view Install::managedBy() const {
    switch (kind) {
    case AppImage: return {};
    case Flatpak: return "Flatpak 版由 Flatpak 更新: flatpak update";
    case Package: return "这份 HX-Top 不是 AppImage, 更新请用安装它的软件包管理器或重新编译";
    }
    return {};
}

void Install::write(json::Writer &w) const {
    w.beginObject().field("kind", kind == AppImage ? "appimage" : kind == Flatpak ? "flatpak" : "package");
    if (kind == AppImage)
        w.field("path", format::lossy(path));
    w.endObject();
}

void Release::write(json::Writer &w) const {
    w.beginObject()
        .field("tag", tag)
        .field("version", version)
        .field("asset", asset)
        .field("url", url)
        .field("size", size)
        .field("sha1", sha1)
        .field("page", page)
        .endObject();
}

void Check::write(json::Writer &w) const {
    w.beginObject().field("current", current).key("install");
    install.write(w);
    w.key("latest");
    if (latest)
        latest->write(w);
    else
        w.null();
    w.field("update_available", updateAvailable).key("managed_by");
    if (auto m = install.managedBy(); !m.empty())
        w.value(m);
    else
        w.null();
    w.endObject();
}

bool isNewer(std::string_view latest, std::string_view current) {
    auto a = parts(latest), b = parts(current);
    auto n = std::max(a.size(), b.size());
    a.resize(n, 0);
    b.resize(n, 0);
    return a > b;
}

std::optional<std::string> tagFromRedirect(std::string_view url) {
    url = format::trim(url);
    auto at = url.find("/releases/tag/");
    if (at == std::string_view::npos)
        return std::nullopt;
    auto tag = url.substr(at + 14);
    while (!tag.empty() && tag.back() == '/')
        tag.remove_suffix(1);
    if (tag.empty())
        return std::nullopt;
    return std::string(tag);
}

std::optional<std::pair<std::uint64_t, std::string>> parseZsync(std::string_view head, std::string *err) {
    std::optional<std::uint64_t> len;
    std::optional<std::string> sha;
    std::size_t pos = 0;
    while (pos < head.size()) {
        auto end = head.find('\n', pos);
        auto line = head.substr(pos, end == std::string_view::npos ? std::string_view::npos : end - pos);
        if (line.empty())
            break;
        if (auto c = line.find(": "); c != std::string_view::npos) {
            auto k = line.substr(0, c), v = format::trim(line.substr(c + 2));
            if (k == "Length") {
                try {
                    std::size_t used = 0;
                    auto n = std::stoull(std::string(v), &used);
                    len = used == v.size() ? std::optional(n) : std::nullopt;
                } catch (...) {
                    len.reset();
                }
            } else if (k == "SHA-1") {
                std::string s(v);
                std::transform(s.begin(), s.end(), s.begin(), [](unsigned char ch) { return std::tolower(ch); });
                sha = s;
            }
        }
        if (end == std::string_view::npos)
            break;
        pos = end + 1;
    }
    if (len && sha && sha->size() == 40)
        return std::pair{*len, *sha};
    if (err)
        *err = ".zsync 里没有 Length 和 SHA-1";
    return std::nullopt;
}

Release latest() {
    const char *env = std::getenv("HX_TOP_RELEASES");
    std::string base = env ? env : kReleases;
    std::string tag;
    try {
        tag = latestTag(base);
    } catch (const std::exception &e) {
        throw std::runtime_error(std::string("查询最新版本失败: ") + e.what());
    }
    Release r;
    r.tag = tag;
    r.version = tag;
    while (!r.version.empty() && r.version.front() == 'v')
        r.version.erase(0, 1);
    r.asset = "HX-Top-" + r.version + "-x86_64.AppImage";
    r.url = base + "/download/" + tag + "/" + r.asset;
    std::string zs;
    try {
        zs = curl({"-r", "0-1023", r.url + ".zsync"});
    } catch (const std::exception &e) {
        throw std::runtime_error("读取 " + r.asset + ".zsync 失败: " + e.what());
    }
    std::string err;
    auto z = parseZsync(format::lossy(zs), &err);
    if (!z)
        throw std::runtime_error(err);
    r.size = z->first;
    r.sha1 = z->second;
    r.page = base + "/tag/" + tag;
    return r;
}

Check check(std::string_view current) {
    Check c;
    c.current = std::string(current);
    c.install = Install::detect();
    c.latest = latest();
    c.updateAvailable = isNewer(c.latest->version, current);
    return c;
}

std::string sha1Of(const std::string &path) {
    auto r = run::capture({"sha1sum", path}, hostEnv());
    if (r.status == -1 && r.out.empty())
        throw std::runtime_error("运行 sha1sum 失败: " + r.err);
    auto w = format::splitWs(r.out);
    if (w.empty())
        throw std::runtime_error("sha1sum 没有输出");
    return std::string(w[0]);
}

void install(const Release &release, const std::string &target,
             const std::function<void(std::uint64_t, std::uint64_t)> &progress) {
    auto name = paths::fileName(target);
    if (name.empty())
        throw std::runtime_error("AppImage 路径无效");
    auto part = paths::join(paths::parentDir(target), "." + name + ".update");
    try {
        // curl runs on its own thread so progress can follow the growing file
        run::Result result;
        std::thread t([&] {
            result = run::capture({"curl", "-sSfL", "--max-time", "1800", "-o", part, release.url}, hostEnv());
        });
        std::atomic_bool done = false;
        std::thread waiter([&] {
            t.join();
            done = true;
        });
        while (!done) {
            progress(fileSize(part), release.size);
            std::this_thread::sleep_for(std::chrono::milliseconds(200));
        }
        waiter.join();
        if (!result.ok())
            throw std::runtime_error("下载失败: " + std::string(format::trim(result.err)));
        progress(release.size, release.size);
        auto len = fileSize(part);
        if (release.size > 0 && len != release.size)
            throw std::runtime_error("下载不完整: " + std::to_string(len) + " / " + std::to_string(release.size) + " 字节");
        auto got = sha1Of(part);
        std::string a = got, b = release.sha1;
        std::transform(a.begin(), a.end(), a.begin(), ::tolower);
        std::transform(b.begin(), b.end(), b.begin(), ::tolower);
        if (a != b)
            throw std::runtime_error("SHA-1 不符: " + got + ", 应为 " + release.sha1);
        if (!looksLikeAppImage(part))
            throw std::runtime_error("下载的文件不是 AppImage");
        struct stat st;
        mode_t mode = ::stat(target.c_str(), &st) == 0 ? (st.st_mode & 07777) : 0755;
        mode |= 0100;
        if (::chmod(part.c_str(), mode) != 0 || ::rename(part.c_str(), target.c_str()) != 0)
            throw std::runtime_error("替换 " + target + " 失败: " + std::strerror(errno));
    } catch (...) {
        ::unlink(part.c_str());
        throw;
    }
}

State State::parse(std::string_view text) {
    State s;
    std::size_t pos = 0;
    while (pos <= text.size()) {
        auto end = text.find('\n', pos);
        auto line = text.substr(pos, end == std::string_view::npos ? std::string_view::npos : end - pos);
        if (auto eq = line.find('='); eq != std::string_view::npos) {
            auto k = line.substr(0, eq), v = format::trim(line.substr(eq + 1));
            if (k == "auto")
                s.autoCheck = v != "0";
            else if (k == "last")
                try {
                    s.last = std::stoull(std::string(v));
                } catch (...) {
                    s.last = 0;
                }
        }
        if (end == std::string_view::npos)
            break;
        pos = end + 1;
    }
    return s;
}

State State::load() { return parse(format::readFile(statePath())); }

void State::save() const {
    auto p = statePath();
    std::error_code ec;
    std::filesystem::create_directories(paths::parentDir(p), ec);
    std::ofstream(p) << "auto=" << (autoCheck ? 1 : 0) << "\nlast=" << last << "\n";
}

bool State::due(std::uint64_t t) const { return autoCheck && (t > last ? t - last : 0) >= kDaySecs; }

std::uint64_t now() { return std::uint64_t(std::time(nullptr)); }

} // namespace hx::update
