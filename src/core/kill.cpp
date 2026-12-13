#include "core/kill.h"

#include <cerrno>
#include <csignal>
#include <cstring>
#include <thread>

#include "core/json.h"
#include "core/procfs.h"

namespace hx::kill {

static std::string signal(int pid, int sig) {
    if (::kill(pid, sig) == 0)
        return {};
    int e = errno;
    // the same text Rust's io::Error gives
    return std::string(std::strerror(e)) + " (os error " + std::to_string(e) + ")";
}

EndReport end(const std::vector<Target> &targets, std::chrono::milliseconds grace) {
    EndReport r;
    std::vector<Target> pending;
    for (const auto &t : targets) {
        if (!procfs::isSameProcess(t.pid, t.startTicks)) {
            r.gone.push_back(t.pid);
            continue;
        }
        if (auto err = signal(t.pid, SIGTERM); err.empty())
            pending.push_back(t);
        else
            r.failed.emplace_back(t.pid, err);
    }
    auto deadline = std::chrono::steady_clock::now() + grace;
    while (!pending.empty() && std::chrono::steady_clock::now() < deadline) {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        std::erase_if(pending, [&](const Target &t) {
            bool alive = procfs::isSameProcess(t.pid, t.startTicks);
            if (!alive)
                r.ended.push_back(t.pid);
            return !alive;
        });
    }
    for (const auto &t : pending) {
        if (!procfs::isSameProcess(t.pid, t.startTicks)) {
            r.ended.push_back(t.pid);
            continue;
        }
        if (auto err = signal(t.pid, SIGKILL); err.empty())
            r.killed.push_back(t.pid);
        else
            r.failed.emplace_back(t.pid, err);
    }
    return r;
}

void EndReport::write(json::Writer &w) const {
    w.beginObject().field("ended", ended).field("killed", killed).field("gone", gone).key("failed").beginArray();
    for (const auto &[pid, msg] : failed)
        w.beginArray().value(pid).value(msg).endArray();
    w.endArray().endObject();
}

} // namespace hx::kill
