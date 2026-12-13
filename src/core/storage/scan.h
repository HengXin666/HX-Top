// Parallel disk usage scan: stays on one filesystem, counts allocated blocks, counts a hardlinked file once
#pragma once

#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <unordered_set>
#include <vector>

namespace hx::json {
class Writer;
}

namespace hx::storage {

inline constexpr std::uint32_t kNone = 0xffffffffu;

// Directory names the cleanup rules look at, recorded during the walk so no second walk is needed
inline constexpr const char *kCandidateNames[] = {"target", "node_modules", ".next",    ".docusaurus", "build",
                                                  ".tmp-check", ".wt",       ".hxoa-wt", "workers"};

struct Node {
    std::string name;
    std::uint32_t parent = kNone;
    // files directly inside plus the directory's own blocks
    std::uint64_t own = 0;
    std::uint64_t total = 0;
    std::uint64_t files = 0;
    std::uint64_t allFiles = 0;
    std::int64_t mtime = 0;
    std::uint32_t firstChild = kNone;
    std::uint32_t nextSibling = kNone;
    bool unreadable = false;
};

struct FileEntry {
    std::uint64_t bytes;
    std::uint32_t dir;
    std::string name;
};

struct Stats {
    std::uint64_t bytes = 0, files = 0, dirs = 0;
    // entries that could not be read, mostly permission denied
    std::uint64_t errors = 0;
    // mount points of other filesystems that were not entered
    std::uint64_t otherFs = 0;
    // extra links of hardlinked files, not counted again
    std::uint64_t hardlinks = 0;
    std::uint64_t elapsedMs = 0;
    bool cancelled = false;
    void write(json::Writer &w) const;
};

struct DirView;

struct Tree {
    std::string root;
    std::vector<Node> nodes;
    std::vector<FileEntry> topFiles;
    std::vector<std::uint32_t> candidates;
    Stats stats;

    // children largest first
    std::vector<std::uint32_t> children(std::uint32_t id) const;
    template <class F> void forEachChild(std::uint32_t id, F f) const {
        for (auto c = id < nodes.size() ? nodes[id].firstChild : kNone; c != kNone; c = nodes[c].nextSibling)
            f(c);
    }
    const Node &node(std::uint32_t id) const { return nodes[id]; }
    std::string path(std::uint32_t id) const;
    // root to id, inclusive
    std::vector<std::uint32_t> ancestry(std::uint32_t id) const;
    std::optional<std::uint32_t> find(const std::string &path) const;
    std::string filePath(const FileEntry &f) const;
    void writeView(json::Writer &w, std::uint32_t id, std::size_t depth, std::size_t top) const;
};

struct Progress {
    std::uint64_t bytes = 0, files = 0, dirs = 0, errors = 0, elapsedMs = 0;
    // children of the root with what has been counted under them so far
    std::vector<std::pair<std::string, std::uint64_t>> top;
};

// A scan running on its own threads
class Scan {
public:
    // nullptr and err set when root cannot be scanned
    static std::unique_ptr<Scan> start(const std::string &root, std::size_t topN, std::string *err = nullptr);
    ~Scan();
    Progress progress() const;
    void cancel();
    bool isFinished() const;
    // blocks until the walk is over; a cancelled scan returns what it counted
    Tree join();

    struct Shared;

private:
    std::shared_ptr<Shared> s_;
    std::thread thread_;
    std::optional<Tree> result_;
};

// Whole scan in the calling thread's lifetime; nullopt and err on failure
std::optional<Tree> scan(const std::string &root, std::size_t topN, std::string *err = nullptr);

} // namespace hx::storage
