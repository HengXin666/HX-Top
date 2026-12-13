#include "core/storage_health/cli.h"
#include "core/disk_map/disk_map.h"
#include "core/json.h"
#include "core/storage_health/storage_health.h"

#include <cstdio>

namespace hx::storage_health {
namespace {

int health(cli::Args args, bool json) {
    const auto r = collectUdisks(!cli::has(args, "--no-refresh"));
    if (json) {
        json::Writer w;
        w.beginObject().field("schema", "hx-top/1");
        w.key("drives").beginArray();
        for (const auto &d : r.drives)
            writeJson(w, d);
        w.endArray();
        if (!r.error.isEmpty())
            w.field("error", r.error.toStdString());
        w.endObject();
        cli::print(w.str());
    } else {
        for (const auto &d : r.drives) {
            std::printf("%s  %s  %s  %s\n", qPrintable(verdictText(d.verdict)), qPrintable(d.device),
                        qPrintable(d.model), qPrintable(formatBytesDecimal(d.sizeBytes)));
            for (const auto &row : displayRows(d)) {
                const auto m = row.toMap();
                std::printf("    %-16s %s\n", qPrintable(m.value("label").toString()),
                            qPrintable(m.value("value").toString()));
            }
            for (const auto &reason : d.reasons)
                std::printf("  - %s\n", qPrintable(reason.text));
        }
        if (!r.error.isEmpty())
            std::fprintf(stderr, "hx-top: %s\n", qPrintable(r.error));
    }
    return r.error.isEmpty() ? 0 : 1;
}

int map(cli::Args args, bool json) {
    disk_map::ScanOptions opt;
    for (const auto &a : args)
        if (!a.empty() && a[0] == '/')
            opt.root = a;
    const long long top = cli::opt(args, "--top", 20);
    disk_map::Progress pr;
    auto t = disk_map::scan(opt, pr);
    if (!t)
        throw cli::UsageError("cannot read " + opt.root);
    if (json) {
        json::Writer w;
        w.beginObject()
            .field("schema", "hx-top/1")
            .field("root", opt.root)
            .field("size_bytes", (unsigned long long)t->size)
            .field("files", (unsigned long long)t->files)
            .field("dirs", (unsigned long long)pr.dirs.load())
            .field("unreadable", (unsigned long long)pr.errors.load());
        w.key("top").beginArray();
        long long i = 0;
        for (const auto &c : t->children) {
            if (i++ >= top)
                break;
            w.beginObject()
                .field("name", c->name)
                .field("dir", c->dir)
                .field("size_bytes", (unsigned long long)c->size)
                .endObject();
        }
        w.endArray().endObject();
        return cli::print(w.str());
    }
    std::printf("%s  %s  %llu files\n", opt.root.c_str(), disk_map::formatBytes(t->size).c_str(),
                (unsigned long long)t->files);
    long long i = 0;
    for (const auto &c : t->children) {
        if (i++ >= top)
            break;
        std::printf("  %10s  %s%s\n", disk_map::formatBytes(c->size).c_str(), c->name.c_str(), c->dir ? "/" : "");
    }
    return 0;
}

} // namespace

int runStorageCommand(cli::Args args, bool json) {
    if (args.empty())
        throw cli::UsageError("storage needs health or map");
    if (args[0] == "health")
        return health(args.subspan(1), json);
    if (args[0] == "map")
        return map(args.subspan(1), json);
    throw cli::UsageError("unknown storage command: " + args[0]);
}

} // namespace hx::storage_health
