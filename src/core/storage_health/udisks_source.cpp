// UDisks2 over the system bus. No root: udisks' polkit rules allow SMART reads for the active session.
#include "core/storage_health/storage_health.h"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusInterface>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusReply>
#include <QDBusVariant>
#include <QXmlStreamReader>

namespace {
constexpr auto kSvc = "org.freedesktop.UDisks2";
constexpr auto kRoot = "/org/freedesktop/UDisks2";

struct UdAtaAttr {
    uchar id = 0;
    QString name;
    quint16 flags = 0;
    qint32 value = -1, worst = -1, threshold = -1;
    qint64 pretty = 0;
    qint32 prettyUnit = 0;
    QVariantMap expansion;
};
} // namespace

Q_DECLARE_METATYPE(UdAtaAttr)

QDBusArgument &operator<<(QDBusArgument &a, const UdAtaAttr &v) {
    a.beginStructure();
    a << v.id << v.name << v.flags << v.value << v.worst << v.threshold << v.pretty << v.prettyUnit << v.expansion;
    a.endStructure();
    return a;
}
const QDBusArgument &operator>>(const QDBusArgument &a, UdAtaAttr &v) {
    a.beginStructure();
    a >> v.id >> v.name >> v.flags >> v.value >> v.worst >> v.threshold >> v.pretty >> v.prettyUnit >> v.expansion;
    a.endStructure();
    return a;
}

namespace hx::storage_health {

static QStringList childNodes(const QString &path) {
    QDBusMessage m = QDBusMessage::createMethodCall(kSvc, path, "org.freedesktop.DBus.Introspectable", "Introspect");
    QDBusReply<QString> r = QDBusConnection::systemBus().call(m, QDBus::Block, 5000);
    QStringList out;
    if (!r.isValid())
        return out;
    QXmlStreamReader x(r.value());
    int depth = 0;
    while (!x.atEnd()) {
        x.readNext();
        if (x.isStartElement() && x.name() == QLatin1String("node")) {
            if (depth == 1)
                out << path + QLatin1Char('/') + x.attributes().value("name").toString();
            ++depth;
        } else if (x.isEndElement() && x.name() == QLatin1String("node")) {
            --depth;
        }
    }
    return out;
}

static QVariantMap getAll(const QString &path, const QString &iface) {
    QDBusMessage m = QDBusMessage::createMethodCall(kSvc, path, "org.freedesktop.DBus.Properties", "GetAll");
    m << iface;
    QDBusReply<QVariantMap> r = QDBusConnection::systemBus().call(m, QDBus::Block, 5000);
    return r.isValid() ? r.value() : QVariantMap{};
}

static QDBusMessage callOpt(const QString &path, const QString &iface, const QString &method, int timeout) {
    QDBusMessage m = QDBusMessage::createMethodCall(kSvc, path, iface, method);
    m << QVariantMap{};
    return QDBusConnection::systemBus().call(m, QDBus::Block, timeout);
}

// Unwraps a{sv} whose values may still be QDBusArgument (arrays like temp_sensors).
static QVariantMap plain(const QVariantMap &in) {
    QVariantMap out;
    for (auto it = in.begin(); it != in.end(); ++it) {
        QVariant v = it.value();
        if (v.canConvert<QDBusArgument>()) {
            const QDBusArgument arg = v.value<QDBusArgument>();
            if (arg.currentSignature() == QLatin1String("aq")) {
                QList<quint16> l;
                arg >> l;
                QVariantList vl;
                for (auto q : l)
                    vl << q;
                v = vl;
            } else {
                v = QVariant(arg.currentSignature());
            }
        }
        out.insert(it.key(), v);
    }
    return out;
}

CollectResult collectUdisks(bool refresh) {
    qDBusRegisterMetaType<UdAtaAttr>();
    qDBusRegisterMetaType<QList<UdAtaAttr>>();
    CollectResult res;
    auto bus = QDBusConnection::systemBus();
    if (!bus.isConnected()) {
        res.error = QStringLiteral("连不上系统 D-Bus");
        return res;
    }
    const QStringList drives = childNodes(QString::fromLatin1(kRoot) + "/drives");
    if (drives.isEmpty()) {
        res.error = QStringLiteral("UDisks2 没有返回任何驱动器 (udisks2 服务是否在运行?)");
        return res;
    }
    // Map drive -> whole-disk /dev node.
    QHash<QString, QString> devOf;
    for (const auto &b : childNodes(QString::fromLatin1(kRoot) + "/block_devices")) {
        const auto p = getAll(b, "org.freedesktop.UDisks2.Block");
        const QString drv = p.value("Drive").value<QDBusObjectPath>().path();
        if (drv.isEmpty() || drv == QLatin1String("/"))
            continue;
        if (!getAll(b, "org.freedesktop.UDisks2.Partition").isEmpty())
            continue;
        const QString dev = QString::fromUtf8(p.value("Device").toByteArray()).remove(QChar(0));
        if (!devOf.contains(drv) || dev.size() < devOf[drv].size())
            devOf[drv] = dev;
    }
    for (const auto &path : drives) {
        const auto dp = getAll(path, "org.freedesktop.UDisks2.Drive");
        if (dp.isEmpty())
            continue;
        DriveHealth d;
        d.objectPath = path;
        d.device = devOf.value(path);
        d.source = QStringLiteral("udisks2");
        d.kind = QStringLiteral("other");
        d.model = dp.value("Model").toString().trimmed();
        d.serial = dp.value("Serial").toString();
        d.firmware = dp.value("Revision").toString();
        d.sizeBytes = dp.value("Size").toULongLong();
        if (d.sizeBytes == 0 && dp.value("MediaRemovable").toBool())
            continue; // empty card reader
        if (dp.value("Optical").toBool())
            continue;

        const auto nv = getAll(path, "org.freedesktop.UDisks2.NVMe.Controller");
        const auto at = getAll(path, "org.freedesktop.UDisks2.Drive.Ata");
        if (!nv.isEmpty()) {
            const QString iface = "org.freedesktop.UDisks2.NVMe.Controller";
            if (refresh) {
                auto r = callOpt(path, iface, "SmartUpdate", 15000);
                if (r.type() == QDBusMessage::ErrorMessage)
                    d.raw.insert("smart_update_error", r.errorMessage());
            }
            const auto np = getAll(path, iface);
            auto r = callOpt(path, iface, "SmartGetAttributes", 15000);
            if (r.type() == QDBusMessage::ReplyMessage && !r.arguments().isEmpty()) {
                const QVariantMap attrs = plain(qdbus_cast<QVariantMap>(r.arguments().first()));
                applyNvmeAttributes(d, attrs);
            } else {
                d.kind = QStringLiteral("nvme");
                d.raw.insert("smart_get_error", r.errorMessage());
            }
            applyNvmeCriticalWarning(d, np.value("SmartCriticalWarning").toStringList());
            if (np.value("SmartTemperature").toUInt() > 0)
                d.temperatureC = kelvinToCelsius(np.value("SmartTemperature").toUInt());
            if (np.contains("SmartPowerOnHours"))
                d.powerOnHours = np.value("SmartPowerOnHours").toULongLong();
            d.selftestStatus = np.value("SmartSelftestStatus").toString();
            if (np.value("SmartUpdated").toULongLong() > 0)
                d.smartSupported = true;
        } else if (!at.isEmpty() && at.value("SmartSupported").toBool()) {
            const QString iface = "org.freedesktop.UDisks2.Drive.Ata";
            if (refresh) {
                QDBusMessage m = QDBusMessage::createMethodCall(kSvc, path, iface, "SmartUpdate");
                m << QVariantMap{{"nowakeup", true}};
                auto r = bus.call(m, QDBus::Block, 15000);
                if (r.type() == QDBusMessage::ErrorMessage)
                    d.raw.insert("smart_update_error", r.errorMessage());
            }
            const auto ap = getAll(path, iface);
            auto r = callOpt(path, iface, "SmartGetAttributes", 15000);
            QList<AtaAttribute> rows;
            if (r.type() == QDBusMessage::ReplyMessage && !r.arguments().isEmpty()) {
                const auto list = qdbus_cast<QList<UdAtaAttr>>(r.arguments().first());
                for (const auto &u : list) {
                    qint64 raw = u.pretty;
                    if (u.prettyUnit == 2)
                        raw = u.pretty / 3600000; // ms -> h
                    else if (u.prettyUnit == 4)
                        raw = qint64(u.pretty / 1000.0 - 273.15 + 0.5); // mK -> °C
                    rows.append({u.id, u.name, u.value, u.worst, u.threshold, raw});
                }
            } else {
                d.raw.insert("smart_get_error", r.errorMessage());
            }
            applyAtaAttributes(d, rows);
            d.smartSupported = ap.value("SmartEnabled").toBool() || !rows.isEmpty();
            d.ataFailing = ap.value("SmartFailing").toBool();
            if (ap.value("SmartTemperature").toDouble() > 0)
                d.temperatureC = kelvinToCelsius(ap.value("SmartTemperature").toDouble());
            if (ap.value("SmartPowerOnSeconds").toULongLong() > 0)
                d.powerOnHours = ap.value("SmartPowerOnSeconds").toULongLong() / 3600;
            d.selftestStatus = ap.value("SmartSelftestStatus").toString();
            for (auto it = ap.begin(); it != ap.end(); ++it)
                d.raw.insert(it.key(), it.value());
        }
        assess(d);
        res.drives.append(d);
    }
    return res;
}

} // namespace hx::storage_health
