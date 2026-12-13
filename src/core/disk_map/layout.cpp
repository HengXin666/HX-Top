#include "core/disk_map/disk_map.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace hx::disk_map {

static void ring(const Node &n, int depth, int maxDepth, double start, double span, double minSpan, int top,
                 std::vector<Segment> &out) {
    if (depth > maxDepth || n.size == 0)
        return;
    double a = start;
    uint64_t otherSize = 0;
    int otherCount = 0;
    int idx = 0;
    for (const auto &c : n.children) {
        const double s = span * double(c->size) / double(n.size);
        const int t = depth == 1 ? idx : top;
        ++idx;
        if (s < minSpan) {
            otherSize += c->size;
            ++otherCount;
            continue;
        }
        out.push_back({depth, a, s, c.get(), c->size, t, 0});
        if (c->dir)
            ring(*c, depth + 1, maxDepth, a, s, minSpan, t, out);
        a += s;
    }
    otherSize += n.smallBytes;
    otherCount += int(n.smallCount);
    if (otherSize > 0) {
        const double s = span * double(otherSize) / double(n.size);
        if (s >= minSpan * 0.5)
            out.push_back({depth, a, s, nullptr, otherSize, depth == 1 ? idx : top, otherCount});
    }
}

std::vector<Segment> sunburst(const Node &center, int maxDepth, double minSpan) {
    std::vector<Segment> out;
    ring(center, 1, maxDepth, 0.0, 360.0, minSpan, 0, out);
    return out;
}

namespace {
double worst(const std::vector<double> &row, double side) {
    double sum = 0, mx = 0, mn = std::numeric_limits<double>::max();
    for (double r : row) {
        sum += r;
        mx = std::max(mx, r);
        mn = std::min(mn, r);
    }
    if (sum <= 0 || mn <= 0)
        return std::numeric_limits<double>::max();
    const double s2 = side * side, sum2 = sum * sum;
    return std::max(s2 * mx / sum2, sum2 / (s2 * mn));
}
} // namespace

std::vector<Tile> treemap(const Node &center, double w, double h, int maxItems) {
    std::vector<Tile> items;
    uint64_t rest = center.smallBytes;
    int i = 0;
    for (const auto &c : center.children) {
        if (c->size == 0)
            continue;
        if (i < maxItems)
            items.push_back({0, 0, 0, 0, c.get(), c->size, i});
        else
            rest += c->size;
        ++i;
    }
    if (rest > 0)
        items.push_back({0, 0, 0, 0, nullptr, rest, int(items.size())});
    std::sort(items.begin(), items.end(), [](const Tile &a, const Tile &b) { return a.size > b.size; });
    double total = 0;
    for (auto &t : items)
        total += double(t.size);
    if (total <= 0 || w <= 0 || h <= 0)
        return {};
    const double scale = w * h / total;

    double x = 0, y = 0, rw = w, rh = h;
    size_t pos = 0;
    while (pos < items.size()) {
        const double side = std::min(rw, rh);
        std::vector<double> row;
        size_t end = pos;
        while (end < items.size()) {
            std::vector<double> next = row;
            next.push_back(double(items[end].size) * scale);
            if (!row.empty() && worst(next, side) > worst(row, side))
                break;
            row = std::move(next);
            ++end;
        }
        double sum = 0;
        for (double r : row)
            sum += r;
        if (rw >= rh) { // column on the left
            const double cw = sum / rh;
            double cy = y;
            for (size_t k = pos; k < end; ++k) {
                const double th = (double(items[k].size) * scale) / cw;
                items[k].x = x;
                items[k].y = cy;
                items[k].w = cw;
                items[k].h = th;
                cy += th;
            }
            x += cw;
            rw -= cw;
        } else { // row on top
            const double rh2 = sum / rw;
            double cx = x;
            for (size_t k = pos; k < end; ++k) {
                const double tw = (double(items[k].size) * scale) / rh2;
                items[k].x = cx;
                items[k].y = y;
                items[k].w = tw;
                items[k].h = rh2;
                cx += tw;
            }
            y += rh2;
            rh -= rh2;
        }
        pos = end;
    }
    return items;
}

} // namespace hx::disk_map
