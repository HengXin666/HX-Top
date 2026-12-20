// How each history key reads on a chart: tooltip values and y axis labels in the key's own unit
#include <cmath>

#include "Hx.h"
#include "core/format.h"

namespace {

enum class Kind { Cores, MemBytes, SwapBytes, VramBytes, Percent, Rate, Celsius, Watt };

bool starts(const QString &k, const char *p) {
    return k.startsWith(QLatin1String(p));
}

Kind kindOf(const QString &k) {
    if (k == "cpu")
        return Kind::Cores;
    if (k == "mem")
        return Kind::MemBytes;
    if (k == "swap")
        return Kind::SwapBytes;
    if (starts(k, "vram:"))
        return Kind::VramBytes;
    if (starts(k, "dr:") || starts(k, "dw:") || starts(k, "rx") || starts(k, "tx") || k == "disk" || k == "net")
        return Kind::Rate;
    if (k == "ctemp" || starts(k, "gtemp:"))
        return Kind::Celsius;
    if (starts(k, "gpow:"))
        return Kind::Watt;
    return Kind::Percent;
}

QString num(double v, int decimals) {
    return QString::number(v, 'f', decimals);
}

// 4 -> "4", 2.5 -> "2.5"
QString trimmed(double v) {
    const double r = std::round(v * 10) / 10;
    return std::fabs(r - std::round(r)) < 1e-9 ? num(r, 0) : num(r, 1);
}

QString bytes(double v) {
    return QString::fromStdString(hx::format::bytes(std::uint64_t(std::max(v, 0.0))));
}

} // namespace

Hx::Axis Hx::axisFor(const QString &key) const {
    const auto &d = devices_;
    switch (kindOf(key)) {
    case Kind::Cores: return {d.cpu ? double(d.cpu->threads.size()) / 100.0 : 1.0, 10, QStringLiteral("核")};
    case Kind::MemBytes: return {d.mem ? double(d.mem->total) / 100.0 : 1.0, 1024, {}};
    case Kind::SwapBytes: return {d.mem ? double(d.mem->swapTotal) / 100.0 : 1.0, 1024, {}};
    case Kind::VramBytes:
        for (const auto &g : d.gpus)
            if (key.mid(5) == QString::fromStdString(g.id) && g.vramTotal)
                return {double(*g.vramTotal) / 100.0, 1024, {}};
        return {1, 10, QStringLiteral("%")};
    case Kind::Rate: return {1, 1024, QStringLiteral("/s")};
    case Kind::Celsius: return {1, 10, QStringLiteral("°C")};
    case Kind::Watt: return {1, 10, QStringLiteral("W")};
    case Kind::Percent: break;
    }
    return {1, 10, QStringLiteral("%")};
}

QString Hx::formatAxis(const QString &key, double display) const {
    const auto a = axisFor(key);
    if (a.base == 1024)
        return bytes(display) + (a.unit == "/s" ? QStringLiteral("/s") : QString());
    if (a.unit == "%")
        return trimmed(display) + "%";
    return trimmed(display) + " " + a.unit;
}

QString Hx::formatValue(const QString &key, double v) const {
    const auto a = axisFor(key);
    const double shown = v * a.scale;
    switch (kindOf(key)) {
    case Kind::Cores: return num(shown, 2) + " 核 · " + num(v, 0) + "%";
    case Kind::MemBytes:
    case Kind::SwapBytes: return bytes(shown) + " · " + num(v, 0) + "%";
    case Kind::VramBytes: return a.base == 1024 ? bytes(shown) + " · " + num(v, 0) + "%" : num(v, 0) + "%";
    case Kind::Rate: return bytes(v) + "/s";
    case Kind::Celsius: return num(v, 0) + " °C";
    case Kind::Watt: return num(v, 1) + " W";
    case Kind::Percent: break;
    }
    return num(v, 0) + "%";
}
