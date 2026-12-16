// Clash-compatible controller APIs, read-only enrichment for traced chains. The controller is found from
// the process's own command line and config, never from its name.
#pragma once

#include "types.h"

namespace hx::netchain {

// Controller addresses ("unix:/path", "http://host:port") the process names in its command line
// (-ext-ctl, -ext-ctl-unix) or in the config it was started with (-f / -d: external-controller(-unix)).
QStringList apiCandidates(const Proc &p);

// Secret from the command line or config, if readable. Never logged or reported.
QString apiSecret(const Proc &p);

// GET over "unix:/path" or "http://host:port". Secret goes in Authorization.
bool apiGet(const QString &controller, const QString &secret, const QString &path, QByteArray &body, QString *error,
            int timeoutMs = 1500);

// Tries each candidate's /configs; the first that answers is read (/connections too) into `m`.
bool readProxyApi(ProxyApi &m, const QStringList &candidates, const QString &secret);

// Parsing pieces, public for tests.
void parseApiConfigs(const QByteArray &json, ProxyApi &m);
void parseApiConnections(const QByteArray &json, ProxyApi &m);

} // namespace hx::netchain
