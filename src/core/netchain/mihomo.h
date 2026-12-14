// Finding running mihomo/clash cores and reading their REST API, read-only.
#pragma once

#include "types.h"

namespace hx::netchain {

// True for a mihomo/clash core binary (not the Verge GUI or its service).
bool isMihomoProc(const Proc &p);

// Config path, controller and settings from the command line and config file.
// Never writes anything; an unreadable config leaves fields empty.
MihomoInstance describeMihomo(const Proc &p);

// GET over "unix:/path" or "http://host:port". Secret goes in Authorization.
bool mihomoGet(const QString &controller, const QString &secret, const QString &path, QByteArray &body, QString *error,
               int timeoutMs = 1500);

// Fills conns, rules, totals and tun/mode from /configs, /connections, /rules.
void readMihomoApi(MihomoInstance &m, const QString &secret);

// Parsing pieces, public for fixtures.
void parseMihomoConfigs(const QByteArray &json, MihomoInstance &m);
void parseMihomoConnections(const QByteArray &json, MihomoInstance &m);
void parseMihomoRules(const QByteArray &json, MihomoInstance &m);

// Secret from the instance's config file, if readable. Never logged or reported.
QString mihomoSecret(const Proc &p);

} // namespace hx::netchain
