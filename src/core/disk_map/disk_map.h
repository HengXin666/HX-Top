// Filelight-style space map: a parallel, cancellable, one-filesystem scan into a size tree,
// plus pure sunburst and squarified treemap layouts the QML view draws as is.
#pragma once

#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace hx::disk_map {

struct Node {
    std::string name;
    Node *parent = nullptr;
    bool dir = false;
    uint64_t size = 0;       // allocated bytes, whole subtree after finish()
    uint64_t smallBytes = 0; // files below the keep threshold, folded into the directory
    uint32_t smallCount = 0;
    uint64_t files = 0;                          // files in subtree
    std::vector<std::unique_ptr<Node>> children; // sorted by size, descending
    std::string path() const;
};

struct ScanOptions {
    std::string root = "/home";
    bool oneFilesystem = true;
    std::vector<std::string> skip = {"/proc", "/sys", "/dev", "/run"};
    uint64_t keepFileBytes = 256 * 1024; // smaller files are summed into their directory
    unsigned threads = 0;                // 0 = min(hardware, 8)
};

struct Progress {
    std::atomic<uint64_t> files{0}, dirs{0}, bytes{0}, errors{0};
    std::atomic<bool> cancel{false};
};

// Blocks until done or cancelled. Returns the root (partial when cancelled), null if root unreadable.
std::unique_ptr<Node> scan(const ScanOptions &opt, Progress &progress);

struct Segment {
    int depth = 0;    // 1 = first ring
    double start = 0; // degrees, 0 = 12 o'clock, clockwise
    double span = 0;
    const Node *node = nullptr; // null for a merged "其他" slice
    uint64_t size = 0;
    int top = 0;   // index of the first-ring ancestor, picks the hue
    int count = 0; // merged items when node is null
};

// maxDepth rings, slices under minSpan degrees merged per parent into one "其他" slice.
std::vector<Segment> sunburst(const Node &center, int maxDepth = 5, double minSpan = 1.2);

struct Tile {
    double x = 0, y = 0, w = 0, h = 0;
    const Node *node = nullptr; // null = "其他"
    uint64_t size = 0;
    int index = 0;
};
// Squarified treemap of center's children (up to maxItems, rest merged) in a w x h box.
std::vector<Tile> treemap(const Node &center, double w, double h, int maxItems = 40);

std::string formatBytes(uint64_t bytes); // binary units: 12.3 GiB

} // namespace hx::disk_map
