// 网络 page data: interfaces (网卡) and per-process proxy chains (链路), gathered
// every 2 s on the service thread only while the page is shown.
#pragma once

#include "PollingService.h"

#include <QtQml/qqmlregistration.h>
#include <memory>

namespace hx::netchain {
class Sampler;
class NicSampler;
} // namespace hx::netchain

class NetChainService : public PollingService {
    Q_OBJECT
    QML_ELEMENT

public:
    explicit NetChainService(QObject *parent = nullptr);
    ~NetChainService() override;

protected:
    QVariant gather() override;

private:
    std::unique_ptr<hx::netchain::Sampler> sampler_;
    std::unique_ptr<hx::netchain::NicSampler> nics_;
};
