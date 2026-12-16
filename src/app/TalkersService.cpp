#include "TalkersService.h"

#include <QVariantMap>

#include "core/talkers.h"

TalkersService::TalkersService(QObject *parent)
    : PollingService(parent), sampler_(std::make_unique<hx::talkers::Sampler>()) {
    setIntervalMs(5000);
}

TalkersService::~TalkersService() { stopWorker(); }

QVariant TalkersService::gather() {
    QVariantList out;
    for (const auto &t : sampler_->sample()) {
        if (out.size() == 5)
            break;
        out.push_back(QVariantMap{{"name", QString::fromStdString(t.name)}, {"rx", t.rx}, {"tx", t.tx}});
    }
    return out;
}
