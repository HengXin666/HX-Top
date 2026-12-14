// The lists pages show: problems, processes by origin or app, origins and apps; and process actions
#include <QDateTime>
#include <algorithm>
#include <thread>

#include "Hx.h"
#include "core/desktop.h"
#include "core/format.h"
#include "core/kill.h"
#include "core/shares.h"
#include "core/views.h"

namespace {

QString q(const std::string &s) {
    return QString::fromStdString(s);
}
QString q(std::string_view s) {
    return QString::fromUtf8(s.data(), qsizetype(s.size()));
}
qint64 nowMs() {
    return QDateTime::currentMSecsSinceEpoch();
}

QString kindShort(hx::problems::Kind k) {
    using K = hx::problems::Kind;
    switch (k) {
    case K::IdleHeavy: return "闲置占用";
    case K::Duplicate: return "重复运行";
    case K::SustainedCpu: return "一直很忙";
    case K::Crashes: return "反复崩溃";
    }
    return {};
}

// "12 时 9 分", "38 分", "3 天 4 时"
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

QString Hx::problemKey(const hx::problems::Problem &p, std::size_t i) {
    return q(std::string(hx::problems::key(p.kind))) + "/" + q(p.name) + "/" +
           (p.endPids.empty() ? QString::number(i) : QString::number(p.endPids[0]));
}

void Hx::buildSummary() {
    const auto &a = data_->analysis;
    const auto &probs = data_->problems;
    QVariantList plist;
    int endable = 0;
    std::uint64_t endBytes = 0;
    QVariantList endAll;
    for (std::size_t i = 0; i < probs.size(); ++i) {
        const auto &p = probs[i];
        bool safe = p.safety == hx::rules::Safety::Safe && !p.endPids.empty();
        if (safe) {
            ++endable;
            endBytes += p.rssBytes + p.swapBytes;
            for (int pid : p.endPids)
                endAll.push_back(pid);
        }
        QString sub = q(p.source);
        if (p.workspace != "-" && p.kind != hx::problems::Kind::Crashes)
            sub += " · " + q(p.workspace);
        if (p.runtimeSecs > 0)
            sub += " · 已运行 " + runText(p.runtimeSecs);
        plist.push_back(QVariantMap{{"key", problemKey(p, i)},
                                    {"kind", q(hx::problems::key(p.kind))},
                                    {"kindLabel", kindShort(p.kind)},
                                    {"title", q(hx::problems::title(p.kind))},
                                    {"name", q(p.name)},
                                    {"count", int(p.count)},
                                    {"summary", q(p.summary)},
                                    {"sub", sub},
                                    {"source", q(p.source)},
                                    {"workspace", q(p.workspace)},
                                    {"mem", double(p.rssBytes + p.swapBytes)},
                                    {"cpu", p.cpuPercent},
                                    {"recommendation", q(p.recommendation)},
                                    {"safety", p.safety ? q(hx::rules::key(*p.safety)) : QString()},
                                    {"safetyLabel", p.safety ? q(hx::rules::label(*p.safety)) : QString("先看看")},
                                    {"endPids", intList(p.endPids)},
                                    {"endable", safe}});
    }
    problemRows_.setRows(plist);

    // the biggest groups by label, as the overview's "占用最多" lists them
    struct Top {
        QString label, kind;
        QStringList hints;
        std::uint64_t bytes;
        int n;
    };
    std::vector<Top> tops;
    QStringList running;
    for (const auto &g : a.groups) {
        auto label = q(hx::shares::groupLabel(a, g));
        auto bytes = g.rssBytes + g.swapBytes;
        auto it = std::find_if(tops.begin(), tops.end(), [&](const Top &t) { return t.label == label; });
        if (it == tops.end()) {
            QStringList hints;
            if (g.source.kind == hx::origin::SourceKind::App || g.source.kind == hx::origin::SourceKind::Ide)
                hints << q(g.source.name);
            hints << label;
            tops.push_back({label, q(hx::origin::label(g.source.kind)), hints, bytes, 1});
        } else {
            it->bytes += bytes;
            it->n += 1;
        }
        using K = hx::origin::SourceKind;
        if ((g.source.kind == K::App || g.source.kind == K::Ide) && running.size() < 3 && !running.contains(label))
            running << label;
    }
    std::stable_sort(tops.begin(), tops.end(), [](const Top &x, const Top &y) { return x.bytes > y.bytes; });
    QVariantList topList;
    double maxBytes = tops.empty() ? 1 : double(std::max<std::uint64_t>(tops[0].bytes, 1));
    for (std::size_t i = 0; i < tops.size() && i < 8; ++i)
        topList.push_back(
            QVariantMap{{"key", tops[i].label},
                        {"label", tops[i].n > 1 ? tops[i].label + " x" + QString::number(tops[i].n) : tops[i].label},
                        {"kind", tops[i].kind},
                        {"bytes", double(tops[i].bytes)},
                        {"frac", double(tops[i].bytes) / maxBytes},
                        {"icon", iconFor(tops[i].hints)},
                        {"mono", monogram(tops[i].label, 2)}});
    summary_ = QVariantMap{{"procCount", int(a.snap.procs.size())},
                           {"sourceCount", int(a.groups.size())},
                           {"problemCount", int(probs.size())},
                           {"endableCount", endable},
                           {"endableBytes", double(endBytes)},
                           {"endablePids", endAll},
                           {"topGroups", topList},
                           {"running", running}};
    badges_["problems"] = probs.empty() ? QString() : QString::number(probs.size());
    badges_["origins"] = QString::number(a.groups.size());
    badges_["processes"] = QString::number(a.snap.procs.size());
}

QVariantMap Hx::row(const hx::procs::GroupModel &g) const {
    const auto &a = data_->analysis;
    std::uint64_t swap = 0;
    for (int pid : g.pids)
        swap += a.snap.procs.at(pid).info.swapBytes;
    QStringList hints;
    for (const auto &h : g.hints)
        hints << q(h);
    return QVariantMap{{"key", q(g.key)},
                       {"type", "head"},
                       {"name", q(g.name)},
                       {"sub", q(g.sub)},
                       {"hints", hints},
                       {"mono", q(hx::desktop::monogram(g.name, 2))},
                       {"mem", double(g.mem - std::min(g.mem, swap))},
                       {"swap", double(swap)},
                       {"cores", q(hx::format::cores(g.cpu))},
                       {"count", int(g.pids.size())},
                       {"expanded", expanded_.contains(q(g.key))}};
}

void Hx::buildProcRows() {
    if (!data_)
        return;
    const auto &a = data_->analysis;
    auto mode = procMode_ == "app"    ? hx::procs::Mode::App
                : procMode_ == "flat" ? hx::procs::Mode::Flat
                                      : hx::procs::Mode::Origin;
    auto groups = hx::procs::build(a, mode, procQuery_.toLower().toStdString());
    // groups keep their order for 15 s so rows do not jump around while being read
    if (mode != hx::procs::Mode::Flat && nowMs() - procOrderAt_ < 15000 && procQuery_.isEmpty()) {
        std::stable_sort(groups.begin(), groups.end(), [&](const auto &x, const auto &y) {
            auto ix = procOrder_.indexOf(q(x.key)), iy = procOrder_.indexOf(q(y.key));
            return (ix < 0 ? 1 << 30 : ix) < (iy < 0 ? 1 << 30 : iy);
        });
    } else {
        procOrder_.clear();
        for (const auto &g : groups)
            procOrder_ << q(g.key);
        procOrderAt_ = nowMs();
    }
    QVariantList rows;
    for (const auto &g : groups) {
        bool flat = mode == hx::procs::Mode::Flat;
        auto key = q(g.key);
        if (!flat)
            rows.push_back(row(g));
        if (!flat && !expanded_.contains(key))
            continue;
        std::size_t limit =
            flat || expandedAll_.contains(key) ? g.pids.size() : std::min<std::size_t>(g.pids.size(), 6);
        for (std::size_t i = 0; i < limit; ++i) {
            int pid = g.pids[i];
            const auto &p = a.snap.procs.at(pid);
            const auto &attr = a.attrs.at(pid);
            rows.push_back(QVariantMap{{"key", key + "/" + QString::number(pid)},
                                       {"type", "proc"},
                                       {"pid", pid},
                                       {"title", attr.rule ? q(attr.rule->title) : q(p.info.exeName())},
                                       {"exe", q(p.info.exeName())},
                                       {"mem", double(p.info.rssBytes)},
                                       {"swap", double(p.info.swapBytes)},
                                       {"cores", q(hx::format::cores(hx::procs::cpuOf(a, pid)))},
                                       {"run", runText(p.ageSecs)},
                                       {"flat", flat}});
        }
        if (limit < g.pids.size())
            rows.push_back(QVariantMap{{"key", key + "/more"},
                                       {"type", "more"},
                                       {"group", key},
                                       {"text", QString("还有 %1 个 %2 进程, 点开看全部")
                                                    .arg(g.pids.size() - limit)
                                                    .arg(q(a.snap.procs.at(g.pids[0]).info.exeName()))}});
    }
    procRows_.setRows(rows);
}

void Hx::buildOriginRows() {
    const auto &a = data_->analysis;
    using K = hx::origin::SourceKind;
    const std::pair<K, const char *> sections[] = {
        {K::Agent, "AI 助手和它们开的进程"}, {K::Ide, "编辑器和它们的语言服务"}, {K::Terminal, "在终端里启动的"},
        {K::App, "桌面上打开的应用"},        {K::Container, "容器里跑的"},       {K::Unit, "systemd 服务"},
        {K::Orphan, "启动它的程序已经退出"}, {K::Unknown, "认不出来源"}};
    QVariantList rows;
    for (auto [kind, title] : sections) {
        QVariantList items;
        std::uint64_t total = 0;
        for (const auto &g : a.groups) {
            if (g.source.kind != kind || (g.rssBytes + g.swapBytes < (16ull << 20) && a.groupPorts(g).empty()))
                continue;
            total += g.rssBytes + g.swapBytes;
            auto label = q(hx::shares::groupLabel(a, g));
            QStringList hints;
            if (kind == K::App || kind == K::Ide)
                hints << q(g.source.name);
            hints << label;
            auto ports = a.groupPorts(g);
            QString sub = q(g.source.display()) + " · " + QString::number(g.pids.size()) + " 个进程";
            if (auto t = hx::procs::portsText(ports); !t.empty())
                sub += " · " + q(t);
            items.push_back(QVariantMap{{"key", "g/" + q(g.id)},
                                        {"type", "group"},
                                        {"groupId", q(g.id)},
                                        {"name", label},
                                        {"sub", sub},
                                        {"hints", hints},
                                        {"mono", q(hx::desktop::monogram(label.toStdString(), 2))},
                                        {"mem", double(g.rssBytes + g.swapBytes)},
                                        {"cores", q(hx::format::cores(g.cpuPercent))},
                                        {"endable", int(a.groupTargets(g).size())}});
        }
        if (items.isEmpty())
            continue;
        rows.push_back(QVariantMap{{"key", "s/" + q(hx::origin::key(kind))},
                                   {"type", "section"},
                                   {"name", title},
                                   {"sub", QString("%1 组 · %2").arg(items.size()).arg(q(hx::format::bytes(total)))}});
        rows.append(items);
    }
    originRows_.setRows(rows);
}

void Hx::buildAppRows() {
    const auto &a = data_->analysis;
    auto groups = hx::procs::build(a, hx::procs::Mode::App, {});
    using K = hx::origin::SourceKind;
    auto kindOf = [&](const hx::procs::GroupModel &g) {
        int pid = g.pids[0];
        return a.attrs.at(pid).source.kind;
    };
    QVariantList rows;
    const std::pair<const char *, std::vector<K>> sections[] = {
        {"打开的应用|桌面应用, 编辑器和 Agent, 子进程合在一起算", {K::App, K::Ide, K::Agent}},
        {"终端和容器|在终端或容器里跑的程序", {K::Terminal, K::Container}}};
    for (const auto &[title, kinds] : sections) {
        QVariantList items;
        for (const auto &g : groups)
            if (std::find(kinds.begin(), kinds.end(), kindOf(g)) != kinds.end()) {
                auto r = row(g);
                r["type"] = "app";
                items.push_back(r);
            }
        auto parts = QString(title).split('|');
        rows.push_back(
            QVariantMap{{"key", "s/" + parts[0]}, {"type", "section"}, {"name", parts[0]}, {"sub", parts[1]}});
        if (items.isEmpty())
            rows.push_back(QVariantMap{{"key", "e/" + parts[0]}, {"type", "empty"}, {"name", "现在没有"}});
        rows.append(items);
    }
    appRows_.setRows(rows);
}

void Hx::setProcMode(const QString &m) {
    if (m == procMode_)
        return;
    procMode_ = m;
    procOrderAt_ = 0;
    emit procViewChanged();
    buildProcRows();
}

void Hx::setProcQuery(const QString &qs) {
    if (qs == procQuery_)
        return;
    procQuery_ = qs;
    emit procViewChanged();
    buildProcRows();
}

void Hx::toggleGroup(const QString &key) {
    if (!expanded_.remove(key))
        expanded_.insert(key);
    buildProcRows();
}

void Hx::expandAll(const QString &key) {
    expandedAll_.insert(key);
    buildProcRows();
}

QVariantMap Hx::process(int pid) const {
    if (!data_ || !data_->analysis.snap.procs.contains(pid))
        return {};
    const auto &a = data_->analysis;
    const auto &p = a.snap.procs.at(pid);
    const auto &attr = a.attrs.at(pid);
    QString ports = "无";
    if (auto it = a.ports.find(pid); it != a.ports.end()) {
        QStringList l;
        for (auto port : it->second)
            l << QString::number(port);
        ports = l.join(", ");
    }
    QString cwd = p.info.cwd ? q(*p.info.cwd) : QString("—");
    if (const char *home = std::getenv("HOME"); home && cwd.startsWith(home))
        cwd = "~" + cwd.mid(int(std::strlen(home)));
    auto reason = a.protectedReason(pid);
    return QVariantMap{
        {"pid", pid},
        {"title", attr.rule ? q(attr.rule->title) : q(p.info.exeName())},
        {"exe", q(p.info.exeName())},
        {"hints", QStringList{q(attr.source.name), q(p.info.exeName())}},
        {"source", q(attr.source.display())},
        {"workspace", q(attr.workspace.display())},
        {"workspacePath", attr.workspace.project ? q(*attr.workspace.project) : QString()},
        {"mem", q(hx::format::bytes(p.info.rssBytes)) + " + 交换 " + q(hx::format::bytes(p.info.swapBytes))},
        {"cpu", q(hx::format::cores(hx::procs::cpuOf(a, pid)))},
        {"run", runText(p.ageSecs)},
        {"cwd", cwd},
        {"ports", ports},
        {"cmdline", q(p.info.commandLine())},
        {"safety", attr.rule ? q(hx::rules::key(attr.rule->safety)) : QString()},
        {"safetyLabel", attr.rule ? q(hx::rules::label(attr.rule->safety)) : QString()},
        {"advice",
         attr.rule ? q(attr.rule->advice) : QString("没有认出这个程序; 看命令行和目录判断它是不是你还在用的东西")},
        {"protected", q(reason)},
        {"summary", q(hx::views::explainSummary(a, pid))}};
}

QVariantMap Hx::endPlan(const QVariantList &pids) const {
    QVariantList targets, skipped;
    double bytes = 0;
    if (data_) {
        const auto &a = data_->analysis;
        for (const auto &v : pids) {
            int pid = v.toInt();
            if (!a.snap.procs.contains(pid))
                continue;
            const auto &p = a.snap.procs.at(pid);
            auto why = a.protectedReason(pid);
            QVariantMap e{{"pid", pid}, {"name", q(p.info.exeName())}, {"mem", double(p.memBytes())}};
            if (why.empty()) {
                targets.push_back(e);
                bytes += double(p.memBytes());
            } else {
                e["why"] = q(why);
                skipped.push_back(e);
            }
        }
    }
    return {{"targets", targets}, {"skipped", skipped}, {"bytes", bytes}};
}

QVariantList Hx::groupPids(const QString &groupId) const {
    QVariantList out;
    if (data_)
        for (const auto &g : data_->analysis.groups)
            if (q(g.id) == groupId)
                return intList(g.pids);
    return out;
}

void Hx::endPids(const QVariantList &pids) {
    if (!data_)
        return;
    std::vector<hx::kill::Target> targets;
    for (const auto &v : pids) {
        int pid = v.toInt();
        if (data_->analysis.snap.procs.contains(pid) && data_->analysis.protectedReason(pid).empty())
            targets.push_back({pid, data_->analysis.snap.procs.at(pid).info.startTicks});
    }
    std::thread([this, targets] {
        auto r = hx::kill::end(targets, std::chrono::seconds(5));
        QMetaObject::invokeMethod(this, [this, r] {
            auto done = r.ended.size() + r.killed.size() + r.gone.size();
            if (r.ok())
                emit toast(QString("结束了 %1 个进程").arg(done));
            else {
                emit toast(QString("结束了 %1 个, %2 个结束不了: %3")
                               .arg(done)
                               .arg(r.failed.size())
                               .arg(q(r.failed[0].second)));
                flash("alert", "有进程结束不了", 30);
            }
            std::lock_guard lk(mu_);
            go_ = true;
            cv_.notify_all();
        });
    }).detach();
}

void Hx::updateMood() {
    auto now = nowMs();
    const auto &d = devices_;
    auto held = [&](bool cond, qint64 &since) {
        since = cond ? (since ? since : now) : 0;
        return since && now - since >= 10000;
    };
    bool busy = held((d.cpu && d.cpu->total > 0.8) || peakLast("gpu") > 80, busySince_);
    double hot = std::max(d.cpu && d.cpu->temp ? *d.cpu->temp - 95 : -1.0, -1.0);
    for (const auto &g : d.gpus)
        if (g.temp)
            hot = std::max(hot, *g.temp - 90);
    bool overheating = held(hot >= 0, hotSince_);
    bool swapping = held(d.mem && d.mem->swapOutRate > 20e6, swapSince_);
    QString diskFull;
    if (d.fs)
        for (const auto &f : *d.fs)
            // nearly full: over 97 %, or a real system disk (not a small /boot) under 5 GB and over 90 %
            if (f.isSystem() && (f.usedFraction() > 0.97 ||
                                 (f.total > (16ull << 30) && f.avail < (5ull << 30) && f.usedFraction() > 0.9)))
                diskFull = q(f.mount);
    QString m, why;
    bool sustained = false;
    if (data_)
        for (const auto &p : data_->problems)
            sustained = sustained || p.kind == hx::problems::Kind::SustainedCpu;
    if (!d.cpu) {
        m = "sleepy";
        why = "还没有数据";
    } else if (awaySince_ && now - awaySince_ >= 60000) {
        m = "sleepy";
        why = "窗口在后台";
    } else if (now < flashUntil_) {
        m = flashMood_;
        why = flashWhy_;
    } else if (!diskFull.isEmpty()) {
        m = "concerned";
        why = diskFull + " 快满了";
    } else if (swapping) {
        m = "concerned";
        why = "内存不够, 正在大量换出到交换";
    } else if (overheating) {
        m = "concerned";
        why = "温度过高";
    } else if (sustained) {
        m = "alert";
        why = "有进程一直在吃 CPU";
    } else if (busy) {
        m = "busy";
        why = "负载很高";
    } else if (data_ && data_->problems.empty()) {
        m = "happy";
    } else {
        m = "calm";
    }
    if (m != mood_ || why != moodWhy_) {
        mood_ = m;
        moodWhy_ = why;
        emit moodChanged();
    }
}

double Hx::peakLast(const QString &key) const {
    auto it = hist_.find(key);
    return it == hist_.end() || it->second.empty() ? 0 : it->second.back();
}
