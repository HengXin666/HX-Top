// JSON for the CLI (`hx-top --json net chains`, written with hx::json::Writer like every
// command) and for recorded fixtures (snapshots, QJson is fine there).
#pragma once

#include "types.h"

#include <QJsonObject>
#include <string>

namespace hx::netchain {

std::string reportJson(const Report &r, const QList<Nic> &nics = {});
QJsonObject snapshotToJson(const Snapshot &s);
Snapshot snapshotFromJson(const QJsonObject &o);
Snapshot loadSnapshot(const QString &path, bool *ok = nullptr);

} // namespace hx::netchain
