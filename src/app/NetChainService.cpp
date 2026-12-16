#include "NetChainService.h"

#include "core/netchain/analyze.h"
#include "core/netchain/json.h"
#include "core/netchain/nics.h"
#include "core/netchain/sampler.h"

#include <QJsonDocument>
#include <stdexcept>

NetChainService::NetChainService(QObject *parent)
    : PollingService(parent), sampler_(std::make_unique<hx::netchain::Sampler>()),
      nics_(std::make_unique<hx::netchain::NicSampler>()) {
    setIntervalMs(2000);
}

NetChainService::~NetChainService() {
    stopWorker();
}

QVariant NetChainService::gather() {
    // Same document as `hx-top --json net chains`, so the page and the CLI never disagree.
    // HX_TOP_NETCHAIN_REPLAY=<snapshot.json> (from `net chains --snapshot-out`) replays a recording, for screenshots.
    static const QString replay = qEnvironmentVariable("HX_TOP_NETCHAIN_REPLAY");
    hx::netchain::Snapshot snap = replay.isEmpty() ? sampler_->sample() : hx::netchain::loadSnapshot(replay);
    if (replay.isEmpty() && !sampler_->lastError().isEmpty())
        throw std::runtime_error(sampler_->lastError().toStdString());
    const std::string json = hx::netchain::reportJson(hx::netchain::analyze(snap), nics_->sample());
    return QJsonDocument::fromJson(QByteArray::fromStdString(json)).toVariant();
}
