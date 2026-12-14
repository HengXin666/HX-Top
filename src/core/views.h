// Stable JSON shapes for the CLI; field names and order here are the public contract (schema hx-top/1)
#pragma once

#include <string>

#include "core/analysis.h"
#include "core/json.h"

namespace hx::views {

inline constexpr const char *kSchema = "hx-top/1";

void writeSource(json::Writer &w, const origin::Source &s);
void writeWorkspace(json::Writer &w, const origin::Workspace &ws);
void writeRule(json::Writer &w, const rules::Rule *r);
void writeProcess(json::Writer &w, const Analysis &a, int pid);
void writeGroup(json::Writer &w, const Analysis &a, const origin::Group &g);
std::string groupLabel(const origin::Group &g);

// "pid N 是「...」: ...; 由...在 ... 启动; ..." for explain and the process details
std::string explainSummary(const Analysis &a, int pid);

} // namespace hx::views
