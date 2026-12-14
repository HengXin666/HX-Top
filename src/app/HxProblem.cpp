// The problem detail sheet: why a problem was flagged, the processes behind it, who started them
#include <algorithm>

#include "Hx.h"
#include "core/format.h"

namespace {

QString q(const std::string &s) {
    return QString::fromStdString(s);
}
QString q(std::string_view s) {
    return QString::fromUtf8(s.data(), qsizetype(s.size()));
}

QString runText(double secs) {
    auto s = secs > 0 ? qint64(secs) : 0;
    if (s >= 86400)
        return QString("%1 天 %2 时").arg(s / 86400).arg(s % 86400 / 3600);
    if (s >= 3600)
        return QString("%1 时 %2 分").arg(s / 3600).arg(s % 3600 / 60);
    return QString("%1 分").arg(s / 60);
}

QVariantList intList(const std::vector<int> &v) {
    QVariantList out;
    for (int x : v)
        out.push_back(x);
    return out;
}

} // namespace

QVariantMap Hx::problemDetail(const QString &key) const {
    if (!data_)
        return {};
    const auto &a = data_->analysis;
    const auto &probs = data_->problems;
    for (std::size_t i = 0; i < probs.size(); ++i) {
        const auto &p = probs[i];
        if (problemKey(p, i) != key)
            continue;
        QStringList why;
        for (const auto &w : p.why)
            why << q(w);
        QVariantList procs;
        QString cmdline, folder;
        for (int pid : p.pids) {
            if (!a.snap.procs.contains(pid))
                continue;
            const auto &pr = a.snap.procs.at(pid);
            const auto &attr = a.attrs.at(pid);
            // who started it: the parent chain up to the source, nearest first
            QStringList chain;
            for (int up : attr.chain)
                if (a.snap.procs.contains(up))
                    chain << QString("%1 (pid %2)").arg(q(a.snap.procs.at(up).info.exeName())).arg(up);
            if (chain.isEmpty() && a.snap.procs.contains(pr.info.ppid))
                chain << QString("%1 (pid %2)").arg(q(a.snap.procs.at(pr.info.ppid).info.exeName())).arg(pr.info.ppid);
            QString cwd = pr.info.cwd ? q(*pr.info.cwd) : QString();
            if (cmdline.isEmpty())
                cmdline = q(pr.info.commandLine());
            if (folder.isEmpty())
                folder = attr.workspace.project ? q(*attr.workspace.project) : cwd;
            bool ending = std::find(p.endPids.begin(), p.endPids.end(), pid) != p.endPids.end();
            procs.push_back(QVariantMap{{"pid", pid},
                                        {"name", q(pr.info.exeName())},
                                        {"mem", double(pr.memBytes())},
                                        {"memText", q(hx::format::bytes(pr.info.rssBytes)) + " + 交换 " +
                                                        q(hx::format::bytes(pr.info.swapBytes))},
                                        {"cpu", q(hx::format::cores(hx::procs::cpuOf(a, pid)))},
                                        {"run", runText(pr.ageSecs)},
                                        {"parent", chain.isEmpty() ? QString("—") : chain.join(" ← ")},
                                        {"cwd", cwd.isEmpty() ? QString("—") : cwd},
                                        {"ending", ending},
                                        {"protected", q(a.protectedReason(pid))}});
            if (procs.size() >= 8)
                break;
        }
        bool crash = p.kind == hx::problems::Kind::Crashes;
        QVariantList facts;
        auto fact = [&](const QString &k, const QString &v) {
            if (!v.isEmpty() && v != "-")
                facts.push_back(QVariantMap{{"k", k}, {"v", v}});
        };
        if (crash) {
            fact("程序", q(p.workspace));
            fact("次数", QString("%1 次 / 24 小时").arg(p.count));
        } else {
            fact("内存", q(hx::format::bytes(p.rssBytes)) + " + 交换 " + q(hx::format::bytes(p.swapBytes)));
            fact("处理器", q(hx::format::cores(p.cpuPercent)));
            fact("运行", runText(p.runtimeSecs));
            fact("来源", q(p.source));
            fact("位置", q(p.workspace));
        }
        QString crashCmd;
        if (crash)
            if (auto at = p.recommendation.rfind("coredumpctl info "); at != std::string::npos)
                crashCmd = q(p.recommendation.substr(at));
        return QVariantMap{{"key", key},
                           {"kind", q(hx::problems::key(p.kind))},
                           {"title", q(hx::problems::title(p.kind))},
                           {"name", q(p.name) + (p.count > 1 && !crash ? QString(" × %1").arg(p.count) : QString())},
                           {"summary", q(p.summary)},
                           {"why", why},
                           {"facts", facts},
                           {"procs", procs},
                           {"more", int(p.pids.size()) - int(procs.size())},
                           {"recommendation", q(p.recommendation)},
                           {"safety", p.safety ? q(hx::rules::key(*p.safety)) : QString()},
                           {"safetyLabel", p.safety ? q(hx::rules::label(*p.safety)) : QString("先看看")},
                           {"endPids", intList(p.endPids)},
                           {"endBytes",
                            [&] {
                                double b = 0;
                                for (int pid : p.endPids)
                                    if (a.snap.procs.contains(pid))
                                        b += double(a.snap.procs.at(pid).memBytes());
                                return b;
                            }()},
                           {"firstPid", p.pids.empty() ? 0 : p.pids[0]},
                           {"cmdline", cmdline},
                           {"folder", folder},
                           {"crashCmd", crashCmd}};
    }
    return {};
}
