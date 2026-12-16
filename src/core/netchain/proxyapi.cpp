#include "proxyapi.h"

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
    readable = false;
    if (path.isEmpty())
        return out;
    QFile f(path);
    readable = f.open(QIODevice::ReadOnly);
    if (!readable || f.size() > (4 << 20))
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

QString apiSecret(const Proc &p) {
    QString s = argAfter(p.cmdline, {QStringLiteral("-secret"), QStringLiteral("--secret")});
    if (!s.isEmpty())
        return s;
    bool readable = false;
    return readConfigKeys(configPathOf(p), readable).value(QStringLiteral("secret"));
}

QStringList apiCandidates(const Proc &p) {
    QStringList out;
    bool readable = false;
    const auto cfg = readConfigKeys(configPathOf(p), readable);
    QString unixCtl = argAfter(p.cmdline, {QStringLiteral("-ext-ctl-unix"), QStringLiteral("--ext-ctl-unix")});
    QString httpCtl = argAfter(p.cmdline, {QStringLiteral("-ext-ctl"), QStringLiteral("--ext-ctl")});
    if (unixCtl.isEmpty())
        unixCtl = cfg.value(QStringLiteral("external-controller-unix"));
    if (httpCtl.isEmpty())
        httpCtl = cfg.value(QStringLiteral("external-controller"));
    if (!unixCtl.isEmpty()) {
        if (QFileInfo(unixCtl).isDir())
            for (const QString &f : QDir(unixCtl).entryList(QDir::System | QDir::Files))
                out << QStringLiteral("unix:") + unixCtl + u'/' + f;
        else
            out << QStringLiteral("unix:") + unixCtl;
    }
    if (!httpCtl.isEmpty()) {
        if (httpCtl.startsWith(u':'))
            httpCtl.prepend(QStringLiteral("127.0.0.1"));
        httpCtl.replace(QStringLiteral("0.0.0.0:"), QStringLiteral("127.0.0.1:"));
        out << QStringLiteral("http://") + httpCtl;
    }
    return out;
}

bool apiGet(const QString &controller, const QString &secret, const QString &path, QByteArray &body, QString *error,
            int timeoutMs) {
    QByteArray req = "GET " + path.toUtf8() + " HTTP/1.0\r\nHost: localhost\r\nAccept: application/json\r\n";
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
    if (url.port() <= 0) {
        if (error)
            *error = QStringLiteral("no port");
        return false;
    }
    s.connectToHost(url.host(), quint16(url.port()));
    if (!s.waitForConnected(timeoutMs)) {
        if (error)
            *error = s.errorString();
        return false;
    }
    return httpOver(s, req, body, error, timeoutMs, [&](int t) {
        return s.state() == QAbstractSocket::ConnectedState ? s.waitForReadyRead(t) : false;
    });
}

void parseApiConfigs(const QByteArray &json, ProxyApi &m) {
    const QJsonObject o = QJsonDocument::fromJson(json).object();
    if (o.isEmpty())
        return;
    m.mode = o.value(QLatin1String("mode")).toString(m.mode);
    const QJsonObject tun = o.value(QLatin1String("tun")).toObject();
    m.tunEnabled = tun.value(QLatin1String("enable")).toBool();
    m.tunDevice = tun.value(QLatin1String("device")).toString();
}

void parseApiConnections(const QByteArray &json, ProxyApi &m) {
    const QJsonObject o = QJsonDocument::fromJson(json).object();
    m.upTotal = quint64(o.value(QLatin1String("uploadTotal")).toDouble());
    m.downTotal = quint64(o.value(QLatin1String("downloadTotal")).toDouble());
    m.conns.clear();
    for (const QJsonValue &v : o.value(QLatin1String("connections")).toArray()) {
        const QJsonObject c = v.toObject();
        const QJsonObject md = c.value(QLatin1String("metadata")).toObject();
        ApiConn k;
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

bool readProxyApi(ProxyApi &m, const QStringList &candidates, const QString &secret) {
    QByteArray body;
    QString err;
    for (const QString &c : candidates) {
        if (!apiGet(c, secret, QStringLiteral("/configs"), body, &err, 400))
            continue;
        m.controller = c;
        m.apiReadable = true;
        m.apiError.clear();
        parseApiConfigs(body, m);
        if (apiGet(c, secret, QStringLiteral("/connections"), body, &err))
            parseApiConnections(body, m);
        return true;
    }
    m.controller = candidates.value(0);
    m.apiError = candidates.isEmpty() ? QStringLiteral("no controller") : err;
    return false;
}

} // namespace hx::netchain
