// 总览 network block: the programs moving the most TCP bytes, every 3 s on the service thread while shown
#pragma once

#include "PollingService.h"

#include <QtQml/qqmlregistration.h>
#include <memory>

namespace hx::talkers {
class Sampler;
}

class TalkersService : public PollingService {
    Q_OBJECT
    QML_ELEMENT

public:
    explicit TalkersService(QObject *parent = nullptr);
    ~TalkersService() override;

protected:
    QVariant gather() override;

private:
    std::unique_ptr<hx::talkers::Sampler> sampler_;
};
