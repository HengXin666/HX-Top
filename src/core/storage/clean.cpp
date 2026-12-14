#include "core/storage/clean.h"

#include <cerrno>
#include <climits>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <sys/stat.h>
#include <unistd.h>

#include "core/format.h"
#include "core/json.h"
#include "core/paths.h"

namespace fs = std::filesystem;

namespace hx::storage {
namespace {

std::string ioError(int e) {
    return std::string(std::strerror(e)) + " (os error " + std::to_string(e) + ")";
}

// percent-encodes everything but unreserved characters and '/', as the trash spec asks
std::string encodePath(const std::string &p) {
    std::string out;
    for (unsigned char b : p) {
        if (std::isalnum(b) || b == '-' || b == '_' || b == '.' || b == '~' || b == '/') {
            out += char(b);
        } else {
            char buf[4];
            std::snprintf(buf, sizeof buf, "%%%02X", b);
            out += buf;
        }
    }
    return out;
}

std::optional<dev_t> devOf(const std::string &p) {
    struct stat st;
    if (::stat(p.c_str(), &st) != 0)
        return std::nullopt;
    return st.st_dev;
}

// moves into the home trash with rename(2); another filesystem is refused rather than copied
std::pair<std::optional<std::string>, std::string> trash(const std::string &path, const Env &env) {
    auto files = paths::join(env.trash, "files"), info = paths::join(env.trash, "info");
    std::error_code ec;
    fs::create_directories(files, ec);
    if (!ec)
        fs::create_directories(info, ec);
    if (ec)
        return {std::nullopt, "建不了回收站目录: " + ioError(ec.value())};
    if (devOf(path) != devOf(files))
        return {std::nullopt, "和回收站不在同一个文件系统, 没有移动"};
    auto base = paths::fileName(path);
    if (base.empty())
        base = "item";
    base = format::lossy(base);
    for (int n = 1; n < 10000; ++n) {
        auto name = n == 1 ? base : base + "." + std::to_string(n);
        auto infoPath = paths::join(info, name + ".trashinfo");
        // the info file is created first and exclusively, which reserves the name
        int fd = ::open(infoPath.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0644);
        if (fd < 0)
            continue;
        auto body = "[Trash Info]\nPath=" + encodePath(path) + "\nDeletionDate=" + localTime() + "\n";
        auto target = paths::join(files, name);
        struct stat st;
        bool taken = ::lstat(target.c_str(), &st) == 0 || ::stat(target.c_str(), &st) == 0;
        bool wrote = !taken && ::write(fd, body.data(), body.size()) == ssize_t(body.size());
        ::close(fd);
        if (!wrote) {
            ::unlink(infoPath.c_str());
            continue;
        }
        if (::rename(path.c_str(), target.c_str()) == 0)
            return {target, {}};
        auto err = ioError(errno);
        ::unlink(infoPath.c_str());
        return {std::nullopt, "移动失败: " + err};
    }
    return {std::nullopt, "回收站里同名的太多"};
}

// remove_all never follows symlinks inside the tree
std::string remove(const std::string &p, bool contentsOnly) {
    std::error_code ec;
    if (contentsOnly) {
        for (fs::directory_iterator it(p, ec), end; !ec && it != end; it.increment(ec)) {
            auto child = it->path().string();
            fs::remove_all(it->path(), ec);
            if (ec)
                return child + ": " + ioError(ec.value());
        }
        return ec ? ioError(ec.value()) : std::string();
    }
    fs::remove_all(p, ec);
    return ec ? ioError(ec.value()) : std::string();
}

void writeLog(const Env &env, const Removed &r) {
    std::error_code ec;
    fs::create_directories(paths::parentDir(env.log), ec);
    std::ofstream f(env.log, std::ios::app);
    f << localTime() << ' ' << (r.mode == Mode::Trash ? "trash" : "delete") << ' ' << r.bytes << ' ' << r.path << '\n';
}

} // namespace

std::string_view modeKey(Mode m) {
    return m == Mode::Trash ? "trash" : "permanent";
}

std::optional<Env> Env::fromSystem() {
    auto h = storage::home();
    if (!h)
        return std::nullopt;
    auto xdg = [&](const char *var, const char *fallback) {
        const char *v = std::getenv(var);
        return v && v[0] == '/' ? std::string(v) : paths::join(*h, fallback);
    };
    return Env{*h, ::getuid(), paths::join(xdg("XDG_DATA_HOME", ".local/share"), "Trash"),
               paths::join(xdg("XDG_STATE_HOME", ".local/state"), "hx-top/clean.log")};
}

std::uint64_t Report::freed() const {
    std::uint64_t t = 0;
    for (const auto &r : removed)
        t += r.bytes;
    return t;
}

void Report::write(json::Writer &w) const {
    w.beginObject().key("removed").beginArray();
    for (const auto &r : removed) {
        w.beginObject().field("path", format::lossy(r.path)).field("bytes", r.bytes).field("mode", modeKey(r.mode));
        if (r.trashedAs)
            w.field("trashed_as", format::lossy(*r.trashedAs));
        w.endObject();
    }
    for (auto *list : {&refused, &failed}) {
        w.endArray().key(list == &refused ? "refused" : "failed").beginArray();
        for (const auto &[p, why] : *list)
            w.beginArray().value(format::lossy(p)).value(why).endArray();
    }
    w.endArray();
    // only a cancelled run (the GUI) has these; the CLI never cancels, so its JSON is unchanged
    if (cancelled) {
        w.field("cancelled", true).key("skipped").beginArray();
        for (const auto &p : skipped)
            w.value(format::lossy(p));
        w.endArray();
    }
    w.endObject();
}

std::string refusal(const std::string &path, Mode mode, const Suggestion &s, const Env &env) {
    if (s.rule->infoOnly)
        return "只是显示信息, 不在这里清理";
    if (path.empty() || path[0] != '/')
        return "路径不是规范的绝对路径";
    for (auto c : paths::components(path))
        if (c == "..")
            return "路径不是规范的绝对路径";
    if (path.find("/./") != std::string::npos || format::endsWith(path, "/."))
        return "路径不是规范的绝对路径";
    for (auto c : paths::components(path))
        if (c == ".git")
            return "在 .git 里, 不动";
    struct stat st;
    if (::lstat(path.c_str(), &st) != 0)
        return "已经不存在";
    if (S_ISLNK(st.st_mode))
        return "是符号链接, 不跟随也不删";
    auto parent = paths::parentDir(path);
    char real[PATH_MAX];
    if (parent.empty() || !::realpath(parent.c_str(), real) || parent != real)
        return "上级目录经过符号链接, 不动";
    if (path == env.home)
        return "是主目录本身";
    bool inHome = paths::startsWith(path, env.home);
    bool inTmp = paths::startsWith(path, "/tmp") && paths::components(path).size() > 2;
    if (!inHome && !inTmp)
        return "不在主目录里 (只允许主目录和自己的 /tmp 文件)";
    if (st.st_uid != env.uid)
        return "不属于当前用户";
    if (mode == Mode::Permanent && !s.rule->permanentOk)
        return "这一项只能移到回收站, 不能永久删除";
    if (mode == Mode::Trash && !s.rule->trashOk)
        return "回收站里的东西只能永久删除";
    if (mode == Mode::Trash && paths::startsWith(path, env.trash))
        return "已经在回收站里";
    return {};
}

std::string localTime() {
    std::time_t now = std::time(nullptr);
    std::tm tm{};
    ::localtime_r(&now, &tm);
    char buf[32];
    std::strftime(buf, sizeof buf, "%Y-%m-%dT%H:%M:%S", &tm);
    return buf;
}

Report clean(const std::vector<Suggestion> &items, Mode mode, const Env &env, const CleanControl &control) {
    Report report;
    CleanProgress pg;
    pg.total = items.size();
    for (const auto &s : items)
        pg.bytesTotal += s.bytes;
    auto tell = [&] {
        if (control.onProgress)
            control.onProgress(pg);
    };
    auto stopped = [&] { return control.cancel && control.cancel->load(); };
    for (const auto &s : items) {
        if (!stopped()) {
            pg.current = s.path;
            tell();
        }
        // checked after the report too, so a stop pressed while it was shown holds this item back
        if (stopped()) {
            report.cancelled = true;
            report.skipped.push_back(s.path);
            continue;
        }
        pg.done += 1;
        pg.bytesDone += s.bytes;
        if (auto why = refusal(s.path, mode, s, env); !why.empty()) {
            report.refused.emplace_back(s.path, why);
            pg.problems += 1;
            continue;
        }
        std::optional<std::string> trashedAs;
        std::string err;
        if (mode == Mode::Trash) {
            auto [target, e] = trash(s.path, env);
            trashedAs = target;
            err = e;
        } else if (s.rule->id == "trash") {
            // emptying the trash keeps its files/ and info/ folders
            for (const char *d : {"files", "info", "expunged"}) {
                auto sub = paths::join(s.path, d);
                struct stat st;
                if (::stat(sub.c_str(), &st) == 0 && S_ISDIR(st.st_mode))
                    if (err = remove(sub, true); !err.empty())
                        break;
            }
        } else {
            err = remove(s.path, false);
        }
        if (!err.empty()) {
            report.failed.emplace_back(s.path, err);
            pg.problems += 1;
            continue;
        }
        Removed r{s.path, s.bytes, mode, trashedAs};
        writeLog(env, r);
        pg.freed += s.bytes;
        report.removed.push_back(std::move(r));
    }
    pg.current.clear();
    tell();
    return report;
}

} // namespace hx::storage
