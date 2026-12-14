// `hx-top update [--check] [--json]`
#include <cstdio>
#include <stdexcept>

#include "core/cli.h"
#include "core/json.h"
#include "core/update.h"
#include "hx_version.h"

namespace hx::cli {
namespace {

int fail(bool json, const std::string &msg) {
    if (json) {
        json::Writer w;
        w.beginObject().field("error", msg).endObject();
        print(w.str());
    } else {
        std::fprintf(stderr, "hx-top: %s\n", msg.c_str());
    }
    return 1;
}

int updated(bool isUpdated, const std::string &from, const std::string &to, const std::string &path) {
    json::Writer w;
    w.beginObject().field("updated", isUpdated).field("from", from).field("to", to).field("path", path).endObject();
    return print(w.str());
}

} // namespace

int runUpdate(Args args, bool json) {
    const std::string current = kVersion;
    bool checkOnly = has(args, "--check");
    if (auto m = update::Install::detect().managedBy(); !checkOnly && !m.empty())
        return fail(json, std::string(m));
    update::Check c;
    try {
        c = update::check(current);
    } catch (const std::exception &e) {
        return fail(json, e.what());
    }
    const auto &latest = *c.latest;
    auto managed = c.install.managedBy();
    if (checkOnly) {
        if (json) {
            json::Writer w;
            c.write(w);
            return print(w.str());
        }
        if (c.updateAvailable) {
            std::printf("有新版本 %s (当前 %s)\n", latest.version.c_str(), current.c_str());
            if (!managed.empty())
                std::printf("%.*s\n", int(managed.size()), managed.data());
            else
                std::printf("运行 hx-top update 更新\n");
        } else {
            std::printf("已是最新版本 %s (最新发布 %s)\n", current.c_str(), latest.version.c_str());
        }
        return 0;
    }
    if (c.install.kind != update::Install::AppImage)
        return fail(json, std::string(managed));
    const auto &path = c.install.path;
    if (!c.updateAvailable) {
        if (json)
            return updated(false, current, current, path);
        std::printf("已是最新版本 %s\n", current.c_str());
        return 0;
    }
    std::uint64_t shown = ~0ull;
    try {
        update::install(latest, path, [&](std::uint64_t done, std::uint64_t total) {
            auto pct = total ? done * 100 / total : 0;
            if (!json && pct / 10 != shown) {
                shown = pct / 10;
                std::fprintf(stderr, "下载 %s %llu%%\n", latest.asset.c_str(), (unsigned long long)pct);
            }
        });
    } catch (const std::exception &e) {
        return fail(json, e.what());
    }
    if (json)
        return updated(true, current, latest.version, path);
    std::printf("已更新到 %s: %s\n", latest.version.c_str(), path.c_str());
    return 0;
}

} // namespace hx::cli
