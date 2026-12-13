// `storage df|scan|suggest` (read only) and `storage clean <id...> --yes`
#include <algorithm>

#include "core/cli.h"
#include "core/storage_health/cli.h"
#include "core/storage/clean.h"
#include "core/storage/mounts.h"
#include "core/format.h"
#include "core/views.h"

namespace hx::cli {
namespace {

using namespace hx::storage;

// positional arguments, skipping flags and the values of --depth / --top
std::vector<std::string> positional(Args args) {
    std::vector<std::string> out;
    bool skip = false;
    for (const auto &a : args) {
        if (skip)
            skip = false;
        else if (a == "--depth" || a == "--top")
            skip = true;
        else if (a.rfind("--", 0) != 0)
            out.push_back(a);
    }
    return out;
}

std::string rootArg(const std::vector<std::string> &pos) {
    if (!pos.empty())
        return pos[0];
    auto h = home();
    if (!h)
        throw UsageError("HOME is not set");
    return *h;
}

std::pair<std::uint64_t, std::vector<Suggestion>> suggestionsFor(const std::string &root) {
    auto h = home();
    if (!h)
        throw UsageError("HOME is not set");
    std::string err;
    auto tree = scan(root, 0, &err);
    if (!tree)
        throw UsageError(root + ": " + err);
    return {tree->stats.bytes, suggest(&*tree, *h)};
}

} // namespace

int runStorage(Args args, bool asJson) {
    if (args.empty())
        throw UsageError("storage needs df, scan, suggest, clean, health or map");
    const auto &sub = args[0];
    auto rest = args.subspan(1);
    auto pos = positional(rest);
    if (sub == "health" || sub == "map")
        return storage_health::runStorageCommand(args, asJson);
    if (sub == "df") {
        json::Writer w;
        writeFilesystems(w, listFilesystems());
        return print(w.str());
    }
    if (sub == "scan") {
        auto root = rootArg(pos);
        auto depth = opt(rest, "--depth", 2);
        auto top = opt(rest, "--top", 20);
        std::string err;
        auto tree = scan(root, std::size_t(top), &err);
        if (!tree)
            throw UsageError(root + ": " + err);
        json::Writer w;
        w.beginObject().field("schema", views::kSchema).key("stats");
        tree->stats.write(w);
        w.key("tree");
        tree->writeView(w, 0, std::size_t(depth), std::size_t(top));
        w.key("top_files").beginArray();
        for (const auto &f : tree->topFiles)
            w.beginObject().field("path", format::lossy(tree->filePath(f))).field("bytes", f.bytes).endObject();
        w.endArray().endObject();
        return print(w.str());
    }
    if (sub == "suggest") {
        auto root = rootArg(pos);
        auto [total, list] = suggestionsFor(root);
        json::Writer w;
        w.beginObject()
            .field("schema", views::kSchema)
            .field("root", format::lossy(root))
            .field("total_bytes", total)
            .key("filesystems");
        writeFilesystems(w, listFilesystems());
        w.key("suggestions").beginArray();
        for (const auto &s : list)
            s.write(w);
        w.endArray().endObject();
        return print(w.str());
    }
    if (sub == "clean") {
        if (pos.empty())
            throw UsageError("clean needs suggestion ids from `hx-top --json storage suggest`");
        bool yes = has(rest, "--yes");
        Mode mode = has(rest, "--permanent") ? Mode::Permanent : Mode::Trash;
        auto env = Env::fromSystem();
        if (!env)
            throw UsageError("HOME is not set");
        auto [_, list] = suggestionsFor(env->home);
        std::vector<Suggestion> selected;
        for (const auto &s : list)
            if (std::find(pos.begin(), pos.end(), s.id) != pos.end())
                selected.push_back(s);
        std::vector<std::string> unknown;
        for (const auto &id : pos)
            if (std::none_of(list.begin(), list.end(), [&](const Suggestion &s) { return s.id == id; }))
                unknown.push_back(id);
        std::optional<Report> report;
        if (yes)
            report = clean(selected, mode, *env);
        bool failed = report && (!report->refused.empty() || !report->failed.empty());
        json::Writer w;
        w.beginObject()
            .field("schema", views::kSchema)
            .field("dry_run", !yes)
            .field("mode", modeKey(mode))
            .key("selected")
            .beginArray();
        for (const auto &s : selected)
            s.write(w);
        w.endArray().field("unknown_ids", unknown);
        if (report) {
            w.key("report");
            report->write(w);
        }
        w.endObject();
        print(w.str());
        return failed || !unknown.empty() ? 1 : 0;
    }
    throw UsageError("unknown storage command " + sub);
}

} // namespace hx::cli
