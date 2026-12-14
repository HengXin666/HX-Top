#include "mihomo.h"

#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalSocket>
#include <QRegularExpression>
#include <QTcpSocket>
#include <QUrl>

#include <QDir>

#include <functional>
#include <memory>

namespace hx::netchain {
namespace {

QString argAfter(const QStringList &args, const QStringList &flags) {
    for (int i = 0; i < args.size(); ++i) {
        for (const QString &f : flags) {
            if (args[i] == f && i + 1 < args.size())
                return args[i + 1];
            if (args[i].startsWith(f + u'='))
                return args[i].mid(f.size() + 1);
        }
    }
    return {};
}

QString configPathOf(const Proc &p) {
    QString f = argAfter(p.cmdline, {QStringLiteral("-f"), QStringLiteral("--f")});
    QString d = argAfter(p.cmdline, {QStringLiteral("-d"), QStringLiteral("--d")});
    if (!f.isEmpty())
        return QFileInfo(f).isRelative() && !d.isEmpty() ? d + u'/' + f : f;
    if (!d.isEmpty())
        return d + QStringLiteral("/config.yaml");
    return {};
}

// Top-level scalar keys of a YAML or JSON config. Enough for controller/ports/tun.
QHash<QString, QString> readConfigKeys(const QString &path, bool &readable) {
    QHash<QString, QString> out;
    QFile f(path);
    readable = f.open(QIODevice::ReadOnly);
    if (!readable)
        return out;
    const QByteArray data = f.readAll();
    if (path.endsWith(QLatin1String(".json"))) {
        const QJsonObject o = QJsonDocument::fromJson(data).object();
        for (auto it = o.begin(); it != o.end(); ++it) {
            if (it->isString())
                out.insert(it.key(), it->toString());
            else if (it->isDouble())
                out.insert(it.key(), QString::number(it->toInteger()));
            else if (it->isBool())
                out.insert(it.key(), it->toBool() ? QStringLiteral("true") : QStringLiteral("false"));
            else if (it->isObject() && it.key() == QLatin1String("tun")) {
                const QJsonObject t = it->toObject();
                out.insert(QStringLiteral("tun.enable"), t.value(QLatin1String("enable")).toBool()
                                                             ? QStringLiteral("true")
                                                             : QStringLiteral("false"));
                out.insert(QStringLiteral("tun.device"), t.value(QLatin1String("device")).toString());
            }
        }
        return out;
    }
    static const QRegularExpression top(QStringLiteral("^([A-Za-z0-9_-]+):\\s*(.*?)\\s*$"));
    static const QRegularExpression nested(QStringLiteral("^\\s+([A-Za-z0-9_-]+):\\s*(.*?)\\s*$"));
    QString section;
    for (const QByteArray &raw : data.split('\n')) {
        const QString line = QString::fromUtf8(raw);
        if (line.trimmed().startsWith(u'#'))
            continue;
        auto m = top.match(line);
        if (m.hasMatch()) {
            section = m.captured(2).isEmpty() ? m.captured(1) : QString();
            QString v = m.captured(2);
            if (v.size() >= 2 && (v.startsWith(u'"') || v.startsWith(u'\'')))
                v = v.mid(1, v.size() - 2);
            out.insert(m.captured(1), v);
            continue;
        }
        if (section == QLatin1String("tun")) {
            auto n = nested.match(line);
            if (n.hasMatch())
                out.insert(QStringLiteral("tun.") + n.captured(1), n.captured(2).remove(u'"'));
        }
    }
    return out;
}

QString displayName(const Proc &p) {
    const QString exe = p.exe.isEmpty() ? (p.cmdline.isEmpty() ? QString() : p.cmdline.first()) : p.exe;
    const QString lower = exe.toLower() + u' ' + p.cmdline.join(u' ').toLower();
    if (p.comm == QLatin1String("verge-mihomo") || lower.contains(QLatin1String("clash-verge")))
        return QStringLiteral("Verge mihomo");
    if (lower.contains(QLatin1String("botark")))
        return QStringLiteral("BotArk mihomo");
    if (lower.contains(QLatin1String("hx-pxy")))
        return QStringLiteral("hx-pxy mihomo");
    if (lower.contains(QLatin1String("node-maint-probe")))
        return QStringLiteral("probe mihomo");
    return p.comm.isEmpty() ? QStringLiteral("mihomo") : p.comm;
}

bool httpOver(QIODevice &dev, const QByteArray &req, QByteArray &body, QString *error, int timeoutMs,
              const std::function<bool(int)> &waitRead) {
    dev.write(req);
    QByteArray all;
    for (;;) {
        if (!waitRead(timeoutMs))
            break;
        all += dev.readAll();
    }
    all += dev.readAll();
    int sep = all.indexOf("\r\n\r\n");
    if (sep < 0) {
        if (error)
            *error = QStringLiteral("no HTTP response");
        return false;
    }
    const QByteArray head = all.left(sep);
    if (!head.startsWith("HTTP/1.") || head.mid(9, 3) != "200") {
        if (error)
            *error = QString::fromLatin1(head.left(head.indexOf('\r')));
        return false;
    }
    body = all.mid(sep + 4);
    return true;
}

} // namespace

bool isMihomoProc(const Proc &p) {
    const QString base = QFileInfo(p.exe.isEmpty() && !p.cmdline.isEmpty() ? p.cmdline.first() : p.exe).fileName();
    static const QRegularExpression re(
        QStringLiteral("^(verge-mihomo|mihomo(-.*)?|clash(-meta|-premium)?|clash-verge-mihomo.*)$"));
    return re.match(base).hasMatch() || re.match(p.comm).hasMatch();
}

QString mihomoSecret(const Proc &p) {
    QString s = argAfter(p.cmdline, {QStringLiteral("-secret"), QStringLiteral("--secret")});
    if (!s.isEmpty())
        return s;
    bool readable = false;
    return readConfigKeys(configPathOf(p), readable).value(QStringLiteral("secret"));
}

MihomoInstance describeMihomo(const Proc &p) {
    MihomoInstance m;
    m.pid = p.pid;
    m.name = displayName(p);
    m.configPath = configPathOf(p);
    bool readable = false;
    const auto cfg = readConfigKeys(m.configPath, readable);
    if (!readable && !m.configPath.isEmpty())
        m.apiError = QStringLiteral("config not readable");
    m.mode = cfg.value(QStringLiteral("mode"));
    m.tunEnabled = cfg.value(QStringLiteral("tun.enable")) == QLatin1String("true");
    m.tunDevice = cfg.value(QStringLiteral("tun.device"));
    m.tunAutoRoute = cfg.value(QStringLiteral("tun.auto-route")) == QLatin1String("true");
    m.routingMark = cfg.value(QStringLiteral("routing-mark")).toUInt();
    m.interfaceName = cfg.value(QStringLiteral("interface-name"));
    QString unixCtl = argAfter(p.cmdline, {QStringLiteral("-ext-ctl-unix"), QStringLiteral("--ext-ctl-unix")});
    QString httpCtl = argAfter(p.cmdline, {QStringLiteral("-ext-ctl"), QStringLiteral("--ext-ctl")});
    if (unixCtl.isEmpty())
        unixCtl = cfg.value(QStringLiteral("external-controller-unix"));
    if (httpCtl.isEmpty())
        httpCtl = cfg.value(QStringLiteral("external-controller"));
    if (!unixCtl.isEmpty()) {
        if (QFileInfo(unixCtl).isDir()) {
            // Verge passes the directory; the socket inside is named after the core.
            const QStringList socks = QDir(unixCtl).entryList({QStringLiteral("*.sock")}, QDir::System | QDir::Files);
            if (!socks.isEmpty())
                unixCtl += u'/' + socks.first();
        }
        m.controller = QStringLiteral("unix:") + unixCtl;
    } else if (!httpCtl.isEmpty()) {
        if (httpCtl.startsWith(u':'))
            httpCtl.prepend(QStringLiteral("127.0.0.1"));
        httpCtl.replace(QStringLiteral("0.0.0.0:"), QStringLiteral("127.0.0.1:"));
        m.controller = QStringLiteral("http://") + httpCtl;
    }
    for (const char *key : {"port", "socks-port", "mixed-port", "redir-port", "tproxy-port"}) {
        quint16 port = cfg.value(QLatin1String(key)).toUShort();
        if (port && !m.listenPorts.contains(port))
            m.listenPorts.push_back(port);
    }
    return m;
}

bool mihomoGet(const QString &controller, const QString &secret, const QString &path, QByteArray &body, QString *error,
               int timeoutMs) {
    QByteArray req = "GET " + path.toUtf8() + " HTTP/1.0\r\nHost: mihomo\r\nAccept: application/json\r\n";
    if (!secret.isEmpty())
        req += "Authorization: Bearer " + secret.toUtf8() + "\r\n";
    req += "\r\n";
    if (controller.startsWith(QLatin1String("unix:"))) {
        QLocalSocket s;
        s.connectToServer(controller.mid(5));
        if (!s.waitForConnected(timeoutMs)) {
            if (error)
                *error = s.errorString();
            return false;
        }
        return httpOver(s, req, body, error, timeoutMs, [&](int t) {
            return s.state() == QLocalSocket::ConnectedState ? s.waitForReadyRead(t) : false;
        });
    }
    const QUrl url(controller);
    QTcpSocket s;
    s.connectToHost(url.host(), quint16(url.port(9090)));
    if (!s.waitForConnected(timeoutMs)) {
        if (error)
            *error = s.errorString();
        return false;
    }
    return httpOver(s, req, body, error, timeoutMs, [&](int t) {
        return s.state() == QAbstractSocket::ConnectedState ? s.waitForReadyRead(t) : false;
    });
}

void parseMihomoConfigs(const QByteArray &json, MihomoInstance &m) {
    const QJsonObject o = QJsonDocument::fromJson(json).object();
    if (o.isEmpty())
        return;
    m.mode = o.value(QLatin1String("mode")).toString(m.mode);
    const QJsonObject tun = o.value(QLatin1String("tun")).toObject();
    m.tunEnabled = tun.value(QLatin1String("enable")).toBool();
    m.tunDevice = tun.value(QLatin1String("device")).toString();
    m.tunAutoRoute = tun.value(QLatin1String("auto-route")).toBool();
    m.routingMark = quint32(o.value(QLatin1String("routing-mark")).toInteger());
    m.interfaceName = o.value(QLatin1String("interface-name")).toString();
    for (const char *key : {"port", "socks-port", "mixed-port", "redir-port", "tproxy-port"}) {
        quint16 port = quint16(o.value(QLatin1String(key)).toInt());
        if (port && !m.listenPorts.contains(port))
            m.listenPorts.push_back(port);
    }
}

void parseMihomoConnections(const QByteArray &json, MihomoInstance &m) {
    const QJsonObject o = QJsonDocument::fromJson(json).object();
    m.upTotal = quint64(o.value(QLatin1String("uploadTotal")).toDouble());
    m.downTotal = quint64(o.value(QLatin1String("downloadTotal")).toDouble());
    m.conns.clear();
    for (const QJsonValue &v : o.value(QLatin1String("connections")).toArray()) {
        const QJsonObject c = v.toObject();
        const QJsonObject md = c.value(QLatin1String("metadata")).toObject();
        MihomoConn k;
        k.network = md.value(QLatin1String("network")).toString();
        k.inbound = md.value(QLatin1String("inboundName")).toString();
        k.process = md.value(QLatin1String("process")).toString();
        k.processPath = md.value(QLatin1String("processPath")).toString();
        k.host = md.value(QLatin1String("host")).toString();
        if (k.host.isEmpty())
            k.host = md.value(QLatin1String("sniffHost")).toString();
        k.dstIp = md.value(QLatin1String("destinationIP")).toString();
        k.srcIp = md.value(QLatin1String("sourceIP")).toString();
        k.srcPort = md.value(QLatin1String("sourcePort")).toString().toUShort();
        k.dstPort = md.value(QLatin1String("destinationPort")).toString().toUShort();
        k.remoteDestination = md.value(QLatin1String("remoteDestination")).toString();
        for (const QJsonValue &h : c.value(QLatin1String("chains")).toArray())
            k.chains.push_back(h.toString());
        k.rule = c.value(QLatin1String("rule")).toString();
        k.rulePayload = c.value(QLatin1String("rulePayload")).toString();
        k.up = quint64(c.value(QLatin1String("upload")).toDouble());
        k.down = quint64(c.value(QLatin1String("download")).toDouble());
        m.conns.push_back(k);
    }
}

void parseMihomoRules(const QByteArray &json, MihomoInstance &m) {
    const QJsonArray rules = QJsonDocument::fromJson(json).object().value(QLatin1String("rules")).toArray();
    m.ruleCount = int(rules.size());
    m.rules.clear();
    // Only process rules are kept: they decide whether a proxy core is exempt.
    for (const QJsonValue &v : rules) {
        const QJsonObject r = v.toObject();
        const QString type = r.value(QLatin1String("type")).toString();
        if (!type.startsWith(QLatin1String("Process")))
            continue;
        m.rules.push_back(
            {type, r.value(QLatin1String("payload")).toString(), r.value(QLatin1String("proxy")).toString()});
    }
}

void readMihomoApi(MihomoInstance &m, const QString &secret) {
    if (m.controller.isEmpty()) {
        m.apiError = QStringLiteral("no external controller");
        return;
    }
    QByteArray body;
    QString err;
    if (!mihomoGet(m.controller, secret, QStringLiteral("/configs"), body, &err)) {
        m.apiError = err;
        return;
    }
    m.apiReadable = true;
    m.apiError.clear();
    parseMihomoConfigs(body, m);
    if (mihomoGet(m.controller, secret, QStringLiteral("/connections"), body, &err))
        parseMihomoConnections(body, m);
    if (mihomoGet(m.controller, secret, QStringLiteral("/rules"), body, &err))
        parseMihomoRules(body, m);
}

} // namespace hx::netchain
