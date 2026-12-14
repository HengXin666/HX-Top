#include "topology.h"

#include <algorithm>
#include <functional>
#include <numeric>

#include <QSet>

namespace hx::netchain {
namespace {

int kindRank(const QString &k) {
    static const QStringList order{QStringLiteral("process"), QStringLiteral("others"),  QStringLiteral("proxy"),
                                   QStringLiteral("tun"),     QStringLiteral("nic"),     QStringLiteral("vpn"),
                                   QStringLiteral("bridge"),  QStringLiteral("virtual"), QStringLiteral("loopback"),
                                   QStringLiteral("gateway"), QStringLiteral("internet")};
    const int i = int(order.indexOf(k));
    return i < 0 ? 99 : i;
}

} // namespace

void layoutTopology(Topology &t) {
    const int n = int(t.nodes.size());
    QHash<QString, int> idx;
    for (int i = 0; i < n; ++i)
        idx.insert(t.nodes[i].id, i);
    QList<QList<int>> out(n), in(n);
    for (const TopoEdge &e : std::as_const(t.edges))
        if (!e.loop && idx.contains(e.from) && idx.contains(e.to) && e.from != e.to)
            out[idx[e.from]].push_back(idx[e.to]);
    // A loop wire places its ends like any other wire unless it really closes a cycle
    // (proxy over proxy does not; a core receiving its own outbound back does).
    auto reaches = [&](int from, int to) {
        QList<int> stack{from};
        QSet<int> seen{from};
        while (!stack.isEmpty()) {
            const int v = stack.takeLast();
            if (v == to)
                return true;
            for (int w : std::as_const(out[v]))
                if (!seen.contains(w)) {
                    seen.insert(w);
                    stack.push_back(w);
                }
        }
        return false;
    };
    for (const TopoEdge &e : std::as_const(t.edges))
        if (e.loop && idx.contains(e.from) && idx.contains(e.to) && e.from != e.to && !reaches(idx[e.to], idx[e.from]))
            out[idx[e.from]].push_back(idx[e.to]);

    // Drop wires that close a cycle (depth-first back edges), then longest path from the sources.
    QList<int> mark(n, 0), topo;
    std::function<void(int)> dfs = [&](int v) {
        mark[v] = 1;
        QList<int> keep;
        for (int w : std::as_const(out[v])) {
            if (mark[w] == 1)
                continue;
            keep.push_back(w);
            if (!mark[w])
                dfs(w);
        }
        out[v] = keep;
        mark[v] = 2;
        topo.push_front(v);
    };
    QList<int> starts(n);
    std::iota(starts.begin(), starts.end(), 0);
    std::stable_sort(starts.begin(), starts.end(),
                     [&](int a, int b) { return kindRank(t.nodes[a].kind) < kindRank(t.nodes[b].kind); });
    for (int v : std::as_const(starts))
        if (!mark[v])
            dfs(v);
    for (int v = 0; v < n; ++v)
        for (int w : std::as_const(out[v]))
            in[w].push_back(v);
    const bool anyProgram = std::any_of(t.nodes.cbegin(), t.nodes.cend(), [](const TopoNode &x) {
        return x.kind == QLatin1String("process") || x.kind == QLatin1String("others");
    });
    QList<int> layer(n, 0);
    for (int v : std::as_const(topo)) {
        if (anyProgram && t.nodes[v].kind == QLatin1String("proxy"))
            layer[v] = std::max(layer[v], 1);
        for (int w : std::as_const(out[v]))
            layer[w] = std::max(layer[w], layer[v] + 1);
    }
    int netCol = 0;
    for (int v = 0; v < n; ++v) {
        const QString &k = t.nodes[v].kind;
        if (isNetKind(k))
            netCol = std::max(netCol, layer[v]);
        else if (k != QLatin1String("gateway") && k != QLatin1String("internet"))
            netCol = std::max(netCol, layer[v] + 1);
    }
    for (int v = 0; v < n; ++v) {
        const QString &k = t.nodes[v].kind;
        if (isNetKind(k))
            layer[v] = netCol;
        else if (k == QLatin1String("gateway"))
            layer[v] = netCol + 1;
        else if (k == QLatin1String("internet"))
            layer[v] = netCol + 2;
    }

    // Rows: start by kind then label, then barycenter sweeps right and left.
    const int cols = netCol + 3;
    QList<QList<int>> col(cols);
    QList<int> ordered(n);
    std::iota(ordered.begin(), ordered.end(), 0);
    std::stable_sort(ordered.begin(), ordered.end(), [&](int a, int b) {
        const TopoNode &x = t.nodes[a], &y = t.nodes[b];
        if (kindRank(x.kind) != kindRank(y.kind))
            return kindRank(x.kind) < kindRank(y.kind);
        if (x.up != y.up)
            return x.up;
        return x.label < y.label;
    });
    for (int v : std::as_const(ordered))
        col[layer[v]].push_back(v);
    QList<double> pos(n, 0);
    auto renumber = [&](int c) {
        for (int i = 0; i < col[c].size(); ++i)
            pos[col[c][i]] = i;
    };
    for (int c = 0; c < cols; ++c)
        renumber(c);
    auto sweep = [&](int c, const QList<QList<int>> &nbr) {
        QHash<int, double> bary;
        for (int v : std::as_const(col[c])) {
            double sum = 0;
            int k = 0;
            for (int w : nbr[v])
                if (layer[w] != c) {
                    sum += pos[w] * col[c].size() / std::max<qsizetype>(1, col[layer[w]].size());
                    k++;
                }
            bary.insert(v, k ? sum / k : pos[v]);
        }
        std::stable_sort(col[c].begin(), col[c].end(), [&](int a, int b) { return bary[a] < bary[b]; });
        renumber(c);
    };
    for (int pass = 0; pass < 4; ++pass) {
        for (int c = 1; c < cols; ++c)
            sweep(c, in);
        for (int c = cols - 2; c >= 0; --c)
            sweep(c, out);
    }
    for (int v = 0; v < n; ++v) {
        t.nodes[v].layer = layer[v];
        t.nodes[v].order = int(pos[v]);
    }
}

} // namespace hx::netchain
