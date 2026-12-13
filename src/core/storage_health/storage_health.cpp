#include "core/storage_health/storage_health.h"
#include "core/json.h"

#include <QJsonArray>
#include <QJsonObject>

#include <QJsonDocument>
#include <QLocale>
#include <QMap>
#include <algorithm>
#include <cmath>

namespace hx::storage_health {

QString verdictText(Verdict v) {
    switch (v) {
    case Verdict::Good: return QStringLiteral("良好");
    case Verdict::Caution: return QStringLiteral("注意");
    case Verdict::Bad: return QStringLiteral("危险");
    default: return QStringLiteral("未知");
    }
}

QString verdictKey(Verdict v) {
    switch (v) {
    case Verdict::Good: return QStringLiteral("good");
    case Verdict::Caution: return QStringLiteral("caution");
    case Verdict::Bad: return QStringLiteral("bad");
    default: return QStringLiteral("unknown");
    }
}

QString maskSerial(const QString &s) {
    const QString t = s.trimmed();
    if (t.size() <= 4)
        return QString(t.size(), QLatin1Char('*'));
    return t.left(2) + QString(t.size() - 4, QLatin1Char('*')) + t.right(2);
}

double kelvinToCelsius(double k) {
    return k - 273.15;
}

QString formatBytesDecimal(quint64 b) {
    const char *u[] = {"B", "KB", "MB", "GB", "TB", "PB"};
    double v = double(b);
    int i = 0;
    while (v >= 1000.0 && i < 5) {
        v /= 1000.0;
        ++i;
    }
    return QString::number(v, 'f', i == 0 ? 0 : (v >= 100 ? 1 : 2)) + QLatin1Char(' ') + QLatin1String(u[i]);
}

static std::optional<quint64> u64(const QVariantMap &m, const char *k) {
    auto it = m.constFind(QLatin1String(k));
    if (it == m.constEnd())
        return std::nullopt;
    bool ok = false;
    const quint64 v = it->toULongLong(&ok);
    return ok ? std::optional<quint64>(v) : std::nullopt;
}

void applyNvmeAttributes(DriveHealth &d, const QVariantMap &a) {
    d.kind = QStringLiteral("nvme");
    d.smartSupported = true;
    for (auto it = a.begin(); it != a.end(); ++it)
        d.raw.insert(it.key(), it.value());
    if (auto v = u64(a, "avail_spare"))
        d.availSpare = int(*v);
    if (auto v = u64(a, "spare_thresh"))
        d.spareThreshold = int(*v);
    if (auto v = u64(a, "percent_used"))
        d.percentUsed = int(*v);
    d.bytesRead = u64(a, "total_data_read");
    d.bytesWritten = u64(a, "total_data_written");
    d.powerCycles = u64(a, "power_cycles");
    d.unsafeShutdowns = u64(a, "unsafe_shutdowns");
    d.mediaErrors = u64(a, "media_errors");
    d.errorLogEntries = u64(a, "num_err_log_entries");
    d.warnTempMinutes = u64(a, "warning_temp_time");
    d.critTempMinutes = u64(a, "critical_temp_time");
    if (auto v = u64(a, "wctemp"); v && *v > 0)
        d.warnTempC = kelvinToCelsius(double(*v));
    if (auto v = u64(a, "cctemp"); v && *v > 0)
        d.critTempC = kelvinToCelsius(double(*v));
}

void applyNvmeCriticalWarning(DriveHealth &d, const QStringList &bits) {
    d.criticalWarnings = bits;
}

void applyAtaAttributes(DriveHealth &d, const QList<AtaAttribute> &rows) {
    d.kind = QStringLiteral("ata");
    d.smartSupported = true;
    d.ataAttributes = rows;
    for (const auto &r : rows) {
        switch (r.id) {
        case 5: d.reallocated = r.raw; break;
        case 197: d.pending = r.raw; break;
        case 198: d.uncorrectable = r.raw; break;
        case 199: d.crcErrors = r.raw; break;
        case 9:
            if (!d.powerOnHours)
                d.powerOnHours = quint64(r.raw & 0xffffffff);
            break;
        case 12:
            if (!d.powerCycles)
                d.powerCycles = quint64(r.raw);
            break;
        case 174:
        case 192:
            if (!d.unsafeShutdowns)
                d.unsafeShutdowns = quint64(r.raw);
            break;
        case 241:
            if (!d.bytesWritten)
                d.bytesWritten = quint64(r.raw) * 512;
            break; // LBAs on most drives
        case 242:
            if (!d.bytesRead)
                d.bytesRead = quint64(r.raw) * 512;
            break;
        case 194:
        case 190:
            if (!d.temperatureC && (r.raw & 0xff) > 0)
                d.temperatureC = double(r.raw & 0xff);
            break;
        default: break;
        }
    }
}

bool applySmartctlJson(DriveHealth &d, const QByteArray &json, QString *error) {
    QJsonParseError pe;
    const auto doc = QJsonDocument::fromJson(json, &pe);
    if (!doc.isObject()) {
        if (error)
            *error = pe.errorString();
        return false;
    }
    const QJsonObject o = doc.object();
    d.source = QStringLiteral("smartctl");
    d.raw = o.toVariantMap();
    d.model = o.value("model_name").toString(d.model);
    d.serial = o.value("serial_number").toString(d.serial);
    d.firmware = o.value("firmware_version").toString(d.firmware);
    const auto dev = o.value("device").toObject();
    if (!dev.isEmpty())
        d.device = dev.value("name").toString(d.device);
    if (auto c = o.value("user_capacity").toObject(); !c.isEmpty())
        d.sizeBytes = quint64(c.value("bytes").toDouble());
    else if (o.contains("nvme_total_capacity"))
        d.sizeBytes = quint64(o.value("nvme_total_capacity").toDouble());
    if (auto t = o.value("temperature").toObject(); t.contains("current"))
        d.temperatureC = t.value("current").toDouble();
    if (auto p = o.value("power_on_time").toObject(); p.contains("hours"))
        d.powerOnHours = quint64(p.value("hours").toDouble());
    if (o.contains("power_cycle_count"))
        d.powerCycles = quint64(o.value("power_cycle_count").toDouble());
    if (auto s = o.value("smart_status").toObject(); s.contains("passed"))
        d.ataFailing = !s.value("passed").toBool();

    const auto n = o.value("nvme_smart_health_information_log").toObject();
    if (!n.isEmpty()) {
        d.kind = QStringLiteral("nvme");
        d.smartSupported = true;
        const int cw = n.value("critical_warning").toInt();
        static const char *bits[] = {"spare", "temperature", "degraded", "readonly", "volatile_mem", "pmr_readonly"};
        QStringList w;
        for (int i = 0; i < 6; ++i)
            if (cw & (1 << i))
                w << QLatin1String(bits[i]);
        d.criticalWarnings = w;
        auto g = [&](const char *k) { return quint64(n.value(QLatin1String(k)).toDouble()); };
        d.availSpare = int(g("available_spare"));
        d.spareThreshold = int(g("available_spare_threshold"));
        d.percentUsed = int(g("percentage_used"));
        d.bytesRead = g("data_units_read") * 512000ull;
        d.bytesWritten = g("data_units_written") * 512000ull;
        d.powerCycles = g("power_cycles");
        d.powerOnHours = g("power_on_hours");
        d.unsafeShutdowns = g("unsafe_shutdowns");
        d.mediaErrors = g("media_errors");
        d.errorLogEntries = g("num_err_log_entries");
        d.warnTempMinutes = g("warning_temp_time");
        d.critTempMinutes = g("critical_comp_time");
        if (n.contains("temperature"))
            d.temperatureC = n.value("temperature").toDouble();
        if (auto wc = o.value("nvme_warning_composite_temperature"); wc.isDouble())
            d.warnTempC = wc.toDouble();
        if (auto cc = o.value("nvme_critical_composite_temperature"); cc.isDouble())
            d.critTempC = cc.toDouble();
    }
    const auto table = o.value("ata_smart_attributes").toObject().value("table").toArray();
    if (!table.isEmpty()) {
        QList<AtaAttribute> rows;
        for (const auto &v : table) {
            const auto r = v.toObject();
            rows.append({r.value("id").toInt(), r.value("name").toString(), r.value("value").toInt(-1),
                         r.value("worst").toInt(-1), r.value("thresh").toInt(-1),
                         qint64(r.value("raw").toObject().value("value").toDouble())});
        }
        applyAtaAttributes(d, rows);
    }
    return true;
}

static void add(DriveHealth &d, Verdict v, const QString &t) {
    d.reasons.append({v, t});
}

void assess(DriveHealth &d) {
    d.reasons.clear();
    if (!d.smartSupported) {
        d.verdict = Verdict::Unknown;
        add(d, Verdict::Unknown, QStringLiteral("这块盘没有提供 SMART 数据"));
        return;
    }
    static const QMap<QString, QString> cwText = {
        {"spare", "备用块已低于阈值"},
        {"temperature", "温度超出厂商限值"},
        {"degraded", "介质或内部错误导致可靠性下降"},
        {"readonly", "盘已进入只读模式"},
        {"volatile_mem", "掉电保护电容失效"},
        {"pmr_readonly", "持久内存区已只读"},
    };
    for (const auto &b : d.criticalWarnings)
        add(d, b == QLatin1String("temperature") ? Verdict::Caution : Verdict::Bad,
            QStringLiteral("盘自报严重警告: %1").arg(cwText.value(b, b)));

    if (d.availSpare && d.spareThreshold) {
        if (*d.availSpare <= *d.spareThreshold)
            add(d, Verdict::Bad,
                QStringLiteral("可用备用块 %1%，已到厂商阈值 %2%").arg(*d.availSpare).arg(*d.spareThreshold));
        else if (*d.availSpare < *d.spareThreshold + 10)
            add(d, Verdict::Caution,
                QStringLiteral("可用备用块 %1%，接近阈值 %2%").arg(*d.availSpare).arg(*d.spareThreshold));
    }
    if (d.percentUsed) {
        if (*d.percentUsed >= 100)
            add(d, Verdict::Bad, QStringLiteral("寿命已用 %1%，超过厂商额定写入量").arg(*d.percentUsed));
        else if (*d.percentUsed >= 90)
            add(d, Verdict::Caution, QStringLiteral("寿命已用 %1%，接近额定写入量").arg(*d.percentUsed));
    }
    if (d.mediaErrors && *d.mediaErrors > 0)
        add(d, Verdict::Caution, QStringLiteral("出现 %1 次介质与数据完整性错误 (0x0E)，建议备份").arg(*d.mediaErrors));
    if (d.temperatureC) {
        const double t = *d.temperatureC;
        const double warn = d.warnTempC.value_or(d.kind == QLatin1String("ata") ? 55.0 : 70.0);
        if (d.critTempC && t >= *d.critTempC)
            add(d, Verdict::Bad,
                QStringLiteral("当前 %1 °C，已达临界温度 %2 °C").arg(t, 0, 'f', 0).arg(*d.critTempC, 0, 'f', 0));
        else if (t >= warn)
            add(d, Verdict::Caution,
                QStringLiteral("当前 %1 °C，超过警告温度 %2 °C").arg(t, 0, 'f', 0).arg(warn, 0, 'f', 0));
    }
    if (d.critTempMinutes && *d.critTempMinutes > 0)
        add(d, Verdict::Caution, QStringLiteral("累计在临界温度以上运行 %1 分钟").arg(*d.critTempMinutes));

    if (d.ataFailing)
        add(d, Verdict::Bad, QStringLiteral("盘自检判定即将故障 (SMART FAILING)"));
    for (const auto &a : d.ataAttributes)
        if (a.threshold > 0 && a.value >= 0 && a.value <= a.threshold)
            add(d, Verdict::Bad,
                QStringLiteral("属性 %1 %2 当前值 %3 已低于阈值 %4")
                    .arg(a.id)
                    .arg(a.name)
                    .arg(a.value)
                    .arg(a.threshold));
    if (d.reallocated && *d.reallocated > 0)
        add(d, Verdict::Caution, QStringLiteral("已重映射 %1 个坏扇区").arg(*d.reallocated));
    if (d.pending && *d.pending > 0)
        add(d, Verdict::Caution, QStringLiteral("%1 个扇区待重映射 (读不出来)").arg(*d.pending));
    if (d.uncorrectable && *d.uncorrectable > 0)
        add(d, Verdict::Caution, QStringLiteral("%1 个扇区无法纠正").arg(*d.uncorrectable));
    if (d.crcErrors && *d.crcErrors > 0)
        add(d, Verdict::Caution, QStringLiteral("接口 CRC 错误 %1 次，多半是数据线或接口问题").arg(*d.crcErrors));

    Verdict worst = Verdict::Good;
    for (const auto &r : d.reasons)
        if (int(r.level) > int(worst) && r.level != Verdict::Unknown)
            worst = r.level;
    d.verdict = worst;

    // Informational lines never change the verdict.
    if (d.reasons.isEmpty())
        add(d, Verdict::Good, QStringLiteral("没有发现坏块、介质错误或过热，寿命和备用块都充足"));
    if (d.unsafeShutdowns && *d.unsafeShutdowns > 0) {
        QString t = QStringLiteral("异常断电 %1 次").arg(*d.unsafeShutdowns);
        if (d.powerCycles && *d.powerCycles > 0)
            t += QStringLiteral("，占通电次数 %1%")
                     .arg(100.0 * double(*d.unsafeShutdowns) / double(*d.powerCycles), 0, 'f', 1);
        t += QStringLiteral("；不影响判定，但尽量正常关机");
        add(d, Verdict::Good, t);
    }
    if (d.errorLogEntries && *d.errorLogEntries > 0 && (!d.mediaErrors || *d.mediaErrors == 0))
        add(d, Verdict::Good,
            QStringLiteral("错误日志 %1 条，但没有介质错误；多为系统发出盘不支持的命令，不影响判定")
                .arg(*d.errorLogEntries));
}

static std::optional<double> r1(const std::optional<double> &v) {
    return v ? std::optional<double>(std::round(*v * 10) / 10) : std::nullopt;
}
static std::optional<long long> i64(const std::optional<qint64> &v) {
    return v ? std::optional<long long>(*v) : std::nullopt;
}
static std::optional<unsigned long long> u(const std::optional<quint64> &v) {
    return v ? std::optional<unsigned long long>(*v) : std::nullopt;
}

void writeJson(json::Writer &w, const DriveHealth &d) {
    auto s = [](const QString &q) { return q.toStdString(); };
    w.beginObject()
        .field("device", s(d.device))
        .field("model", s(d.model))
        .field("serial", s(maskSerial(d.serial)))
        .field("firmware", s(d.firmware))
        .field("kind", s(d.kind))
        .field("size_bytes", (unsigned long long)d.sizeBytes)
        .field("source", s(d.source))
        .field("object_path", s(d.objectPath))
        .field("smart_supported", d.smartSupported)
        .field("verdict", s(verdictKey(d.verdict)))
        .field("verdict_text", s(verdictText(d.verdict)));
    w.key("reasons").beginArray();
    for (const auto &r : d.reasons)
        w.beginObject().field("level", s(verdictKey(r.level))).field("text", s(r.text)).endObject();
    w.endArray();
    w.field("temperature_c", r1(d.temperatureC))
        .field("warning_temp_c", r1(d.warnTempC))
        .field("critical_temp_c", r1(d.critTempC));
    w.key("critical_warnings").beginArray();
    for (const auto &c : d.criticalWarnings)
        w.value(s(c));
    w.endArray();
    w.field("percent_used", d.percentUsed)
        .field("available_spare", d.availSpare)
        .field("available_spare_threshold", d.spareThreshold)
        .field("bytes_read", u(d.bytesRead))
        .field("bytes_written", u(d.bytesWritten))
        .field("power_on_hours", u(d.powerOnHours))
        .field("power_cycles", u(d.powerCycles))
        .field("unsafe_shutdowns", u(d.unsafeShutdowns))
        .field("media_errors", u(d.mediaErrors))
        .field("error_log_entries", u(d.errorLogEntries))
        .field("warning_temp_minutes", u(d.warnTempMinutes))
        .field("critical_temp_minutes", u(d.critTempMinutes));
    if (d.kind == QLatin1String("ata")) {
        w.field("reallocated_sectors", i64(d.reallocated))
            .field("pending_sectors", i64(d.pending))
            .field("uncorrectable_sectors", i64(d.uncorrectable))
            .field("crc_errors", i64(d.crcErrors))
            .field("smart_failing", d.ataFailing);
        w.key("ata_attributes").beginArray();
        for (const auto &a : d.ataAttributes)
            w.beginObject()
                .field("id", a.id)
                .field("name", s(a.name))
                .field("value", a.value)
                .field("worst", a.worst)
                .field("threshold", a.threshold)
                .field("raw", (long long)a.raw)
                .endObject();
        w.endArray();
    }
    w.field("selftest_status", s(d.selftestStatus));
    w.endObject();
}

std::string toJsonString(const DriveHealth &d) {
    json::Writer w;
    writeJson(w, d);
    return w.take();
}

QVariantList displayRows(const DriveHealth &d) {
    QVariantList rows;
    auto row = [&](const char *key, const QString &label, const QString &value, const QVariant &raw,
                   Verdict lv = Verdict::Good) {
        rows.append(QVariantMap{
            {"key", QLatin1String(key)}, {"label", label}, {"value", value}, {"raw", raw}, {"level", verdictKey(lv)}});
    };
    auto n = [](quint64 v) { return QLocale::c().toString(v); };
    Verdict tempLv = Verdict::Good, spareLv = Verdict::Good, wearLv = Verdict::Good;
    if (d.temperatureC) {
        const double w = d.warnTempC.value_or(d.kind == QLatin1String("ata") ? 55.0 : 70.0);
        tempLv = (d.critTempC && *d.temperatureC >= *d.critTempC)
                     ? Verdict::Bad
                     : (*d.temperatureC >= w ? Verdict::Caution : Verdict::Good);
        QString lim = d.warnTempC ? QStringLiteral(" (警告 %1 °C)").arg(*d.warnTempC, 0, 'f', 0) : QString();
        row("temperature", "温度", QStringLiteral("%1 °C%2").arg(*d.temperatureC, 0, 'f', 0).arg(lim), *d.temperatureC,
            tempLv);
    }
    if (d.percentUsed) {
        wearLv = *d.percentUsed >= 100 ? Verdict::Bad : (*d.percentUsed >= 90 ? Verdict::Caution : Verdict::Good);
        QString v = QStringLiteral("已用 %1%").arg(*d.percentUsed);
        if (d.bytesWritten && *d.percentUsed > 0)
            v += QStringLiteral(" · 按已写入量推算还能写约 %1")
                     .arg(formatBytesDecimal(
                         quint64(double(*d.bytesWritten) * (100.0 - *d.percentUsed) / *d.percentUsed)));
        row("percent_used", "寿命", v, *d.percentUsed, wearLv);
    }
    if (d.availSpare) {
        if (d.spareThreshold)
            spareLv = *d.availSpare <= *d.spareThreshold
                          ? Verdict::Bad
                          : (*d.availSpare < *d.spareThreshold + 10 ? Verdict::Caution : Verdict::Good);
        row("available_spare", "可用备用块",
            QStringLiteral("%1% / 阈值 %2%").arg(*d.availSpare).arg(d.spareThreshold.value_or(0)), *d.availSpare,
            spareLv);
    }
    if (d.bytesWritten)
        row("bytes_written", "累计写入", formatBytesDecimal(*d.bytesWritten), double(*d.bytesWritten));
    if (d.bytesRead)
        row("bytes_read", "累计读取", formatBytesDecimal(*d.bytesRead), double(*d.bytesRead));
    if (d.powerOnHours)
        row("power_on_hours", "通电时间",
            QStringLiteral("%1 h (%2 天)").arg(n(*d.powerOnHours)).arg(*d.powerOnHours / 24), double(*d.powerOnHours));
    if (d.powerCycles)
        row("power_cycles", "通电次数", n(*d.powerCycles), double(*d.powerCycles));
    if (d.unsafeShutdowns)
        row("unsafe_shutdowns", "异常断电", QStringLiteral("%1 次").arg(n(*d.unsafeShutdowns)),
            double(*d.unsafeShutdowns));
    if (d.mediaErrors)
        row("media_errors", "介质错误 (0x0E)", n(*d.mediaErrors), double(*d.mediaErrors),
            *d.mediaErrors ? Verdict::Caution : Verdict::Good);
    if (d.errorLogEntries)
        row("error_log_entries", "错误日志条目", n(*d.errorLogEntries), double(*d.errorLogEntries));
    if (d.kind == QLatin1String("nvme"))
        row("critical_warning", "严重警告位",
            d.criticalWarnings.isEmpty() ? QStringLiteral("无") : d.criticalWarnings.join(", "),
            d.criticalWarnings.join(","), d.criticalWarnings.isEmpty() ? Verdict::Good : Verdict::Bad);
    auto ata = [&](const char *k, const char *label, const std::optional<qint64> &v) {
        if (v)
            row(k, QString::fromUtf8(label), QString::number(*v), double(*v),
                *v > 0 ? Verdict::Caution : Verdict::Good);
    };
    ata("reallocated_sectors", "重映射扇区 (05)", d.reallocated);
    ata("pending_sectors", "待映射扇区 (C5)", d.pending);
    ata("uncorrectable_sectors", "不可纠正扇区 (C6)", d.uncorrectable);
    ata("crc_errors", "接口 CRC 错误 (C7)", d.crcErrors);
    return rows;
}

QVariantMap toVariant(const DriveHealth &d) {
    QVariantMap m = QJsonDocument::fromJson(QByteArray::fromStdString(toJsonString(d))).object().toVariantMap();
    m["size_text"] = formatBytesDecimal(d.sizeBytes);
    m["rows"] = displayRows(d);
    return m;
}

} // namespace hx::storage_health
