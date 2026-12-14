// 网络 → 拓扑 data: the interface-centred graph of `hx-top --json net topology`, gathered every second on the
// service thread only while that tab is shown.
#pragma once

#include "PollingService.h"

#include <QtQml/qqmlregistration.h>
#include <memory>

namespace hx::netchain {
class Sampler;
class NicSampler;
} // namespace hx::netchain

class NetTopologyService : public PollingService {
    Q_OBJECT
    QML_ELEMENT

public:
    explicit NetTopologyService(QObject *parent = nullptr);
    ~NetTopologyService() override;

protected:
    QVariant gather() override;

private:
    std::unique_ptr<hx::netchain::Sampler> sampler_;
    std::unique_ptr<hx::netchain::NicSampler> nics_;
};
