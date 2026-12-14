#include "cli.h"

#include "analyze.h"
#include "json.h"
#include "netlink.h"
#include "nics.h"
#include "sampler.h"
#include "topology.h"

#include <QFile>
#include <QJsonDocument>
#include <QThread>

#include <algorithm>
#include <stdexcept>

namespace hx::netchain {
namespace {

std::string optString(hx::cli::Args args, std::string_view name) {
    for (size_t i = 0; i + 1 < args.size(); ++i)
        if (args[i] == name)
            return args[i + 1];
    return {};
}

} // namespace

int runNetCli(hx::cli::Args args, bool) {
    if (args.empty() || (args[0] != "chains" && args[0] != "topology"))
        throw hx::cli::UsageError("net needs a subcommand: chains or topology");
    const bool topology = args[0] == "topology";
    const hx::cli::Args rest = args.subspan(1);
    const int pid = int(hx::cli::opt(rest, "--pid", 0));
    const int intervalMs = int(std::clamp(hx::cli::opt(rest, "--interval-ms", 1000), 100LL, 10000LL));
    // Fixture plumbing: record what was seen, or analyze a recorded snapshot.
    const QString snapOut = QString::fromStdString(optString(rest, "--snapshot-out"));
    const QString snapIn = QString::fromStdString(optString(rest, "--snapshot-in"));

    Snapshot snap;
    QList<Nic> nics;
    if (!snapIn.isEmpty()) {
        QFile f(snapIn);
        if (!f.open(QIODevice::ReadOnly))
            throw hx::cli::UsageError("cannot read " + snapIn.toStdString());
        snap = snapshotFromJson(QJsonDocument::fromJson(f.readAll()).object());
    } else {
        // Two samples: rates (bytes, CPU, resets) need an interval.
        Sampler sampler;
        NicSampler nicSampler;
        sampler.sample();
        nicSampler.sample();
        QThread::msleep(quint64(intervalMs));
        snap = sampler.sample();
        nics = nicSampler.sample();
        if (!sampler.lastError().isEmpty())
            throw std::runtime_error("sock_diag: " + sampler.lastError().toStdString());
    }
    if (!snapOut.isEmpty()) {
        QFile f(snapOut);
        if (f.open(QIODevice::WriteOnly))
            f.write(QJsonDocument(snapshotToJson(snap)).toJson(QJsonDocument::Compact));
    }
    Report r = analyze(snap);
    if (topology)
        return hx::cli::print(
            topologyJson(buildTopology(snap, r, nics, snapIn.isEmpty() ? dumpDefaultRoutes() : QList<DefaultRoute>{})));
    if (pid)
        r = filterPid(r, pid);
    return hx::cli::print(reportJson(r, nics));
}

} // namespace hx::netchain
