// Queries over a finished scan: children largest first, paths, lookups and the JSON view
#include "core/format.h"
#include "core/json.h"
#include "core/paths.h"
#include "core/storage/scan.h"

namespace hx::storage {

std::vector<std::uint32_t> Tree::children(std::uint32_t id) const {
    std::vector<std::uint32_t> out;
    forEachChild(id, [&](std::uint32_t c) { out.push_back(c); });
    return out;
}

std::string Tree::path(std::uint32_t id) const {
    std::vector<const std::string *> parts;
    for (auto cur = id; cur != 0 && cur != kNone; cur = nodes[cur].parent)
        parts.push_back(&nodes[cur].name);
    std::string p = root;
    for (auto it = parts.rbegin(); it != parts.rend(); ++it)
        p = paths::join(p, **it);
    return p;
}

std::vector<std::uint32_t> Tree::ancestry(std::uint32_t id) const {
    std::vector<std::uint32_t> out{id};
    for (auto cur = id; cur != 0 && cur != kNone;) {
        cur = nodes[cur].parent;
        out.push_back(cur);
    }
    return {out.rbegin(), out.rend()};
}

std::optional<std::uint32_t> Tree::find(const std::string &p) const {
    if (!paths::startsWith(p, root))
        return std::nullopt;
    auto rootParts = paths::components(root).size();
    auto parts = paths::components(p);
    std::uint32_t cur = 0;
    for (std::size_t i = rootParts; i < parts.size(); ++i) {
        std::uint32_t hit = kNone;
        forEachChild(cur, [&](std::uint32_t c) {
            if (hit == kNone && nodes[c].name == parts[i])
                hit = c;
        });
        if (hit == kNone)
            return std::nullopt;
        cur = hit;
    }
    return cur;
}

std::string Tree::filePath(const FileEntry &f) const { return paths::join(path(f.dir), f.name); }

void Tree::writeView(json::Writer &w, std::uint32_t id, std::size_t depth, std::size_t top) const {
    const auto &n = node(id);
    auto all = depth == 0 ? std::vector<std::uint32_t>{} : children(id);
    w.beginObject().field("path", format::lossy(path(id))).field("bytes", n.total).field("files", n.allFiles);
    if (n.unreadable)
        w.field("unreadable", true);
    if (!all.empty() && top > 0) {
        w.key("children").beginArray();
        for (std::size_t i = 0; i < all.size() && i < top; ++i)
            writeView(w, all[i], depth - 1, top);
        w.endArray();
    }
    if (all.size() > top)
        w.field("more", all.size() - top);
    w.endObject();
}

void Stats::write(json::Writer &w) const {
    w.beginObject()
        .field("bytes", bytes)
        .field("files", files)
        .field("dirs", dirs)
        .field("errors", errors)
        .field("other_fs", otherFs)
        .field("hardlinks", hardlinks)
        .field("elapsed_ms", elapsedMs)
        .field("cancelled", cancelled)
        .endObject();
}

} // namespace hx::storage
