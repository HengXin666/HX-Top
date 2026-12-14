#include "NetTopologyService.h"

#include "core/netchain/analyze.h"
#include "core/netchain/netlink.h"
#include "core/netchain/nics.h"
#include "core/netchain/sampler.h"
#include "core/netchain/topology.h"

#include <QJsonDocument>
#include <stdexcept>

NetTopologyService::NetTopologyService(QObject *parent)
    : PollingService(parent), sampler_(std::make_unique<hx::netchain::Sampler>()),
      nics_(std::make_unique<hx::netchain::NicSampler>()) {
    setIntervalMs(1000);
}

NetTopologyService::~NetTopologyService() {
    stopWorker();
}

QVariant NetTopologyService::gather() {
    // Same document as `hx-top --json net topology`.
    hx::netchain::Snapshot snap = sampler_->sample();
    if (!sampler_->lastError().isEmpty())
        throw std::runtime_error(sampler_->lastError().toStdString());
    const hx::netchain::Topology t = hx::netchain::buildTopology(snap, hx::netchain::analyze(snap), nics_->sample(),
                                                                 hx::netchain::dumpDefaultRoutes());
    return QJsonDocument::fromJson(QByteArray::fromStdString(hx::netchain::topologyJson(t))).toVariant();
}
