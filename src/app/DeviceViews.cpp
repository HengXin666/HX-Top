// What each device page shows: the chart lines, the big number, six stat tiles, a list and the driver's facts.
// Values are concrete (cores, GB, W, MHz, Wh, time); a percentage is only ever the secondary line
#include <algorithm>
#include <cmath>
#include <functional>

#include "Hx.h"
#include "core/format.h"
#include "core/health.h"
#include "core/procs_model.h"
#include "core/shares.h"

namespace {

QString q(const std::string &s) {
    return QString::fromStdString(s);
}
QString bytes(double b) {
    return q(hx::format::bytes(std::uint64_t(std::max(b, 0.0))));
}
QString rate(double bps) {
    return bytes(bps) + "/s";
}
QString num(double v, int prec) {
    return QString::number(v, 'f', prec);
}
// "3.1 GB" -> ("3.1", "GB")
std::pair<QString, QString> split(const QString &s) {
    auto i = s.indexOf(' ');
    return i < 0 ? std::pair{s, QString()} : std::pair{s.left(i), s.mid(i + 1)};
}

// level: the value's level on core/health's scale ("normal" when it has none)
QVariantMap stat(const QString &label, const QString &value, const QString &unit, const QString &sub,
                 hx::health::Level level = hx::health::Level::Normal) {
    auto lv = hx::health::key(level);
    return {{"label", label},
            {"value", value},
            {"unit", unit},
            {"sub", sub},
            {"level", QString::fromUtf8(lv.data(), qsizetype(lv.size()))}};
}
hx::health::Level levelOf(hx::health::Metric m, const QVariant &v) {
    return v.isValid() ? hx::health::classify(m, v.toDouble()) : hx::health::Level::Normal;
}

QVariantMap item(const QString &name, const QString &sub, const QString &value, double frac = -1) {
    return {{"name", name}, {"sub", sub}, {"value", value}, {"frac", frac}};
}

QVariantMap line(const QString &key, const QString &series, bool main, const QString &name) {
    return {{"key", key}, {"series", series}, {"main", main}, {"name", name}};
}

QString opt(const QVariant &v, const std::function<QString(double)> &f) {
    return v.isValid() ? f(v.toDouble()) : "—";
}

QString timeLeft(const QVariantMap &b) {
    if (!b["power"].isValid() || !b["energy"].isValid() || b["power"].toDouble() < 0.1)
        return {};
    double p = b["power"].toDouble();
    double h = b["charging"].toBool() && b["energyFull"].isValid()
                   ? (b["energyFull"].toDouble() - b["energy"].toDouble()) / p
                   : b["energy"].toDouble() / p;
    return h > 0 ? q(hx::format::hoursMin(h)) : QString();
}

} // namespace

QVariantMap devicePageFor(const Hx &hx, const QString &id, int index) {
    const auto dev = hx.dev();
    QVariantMap page{{"id", id}};
    QVariantList tabs, stats, list, lines, info;
    auto pink = [](const QString &s) { return QString("<font color=\"#ff88ff\">%1</font>").arg(s); };
    if (id == "cpu") {
        auto c = dev["cpu"].toMap();
        if (c.isEmpty())
            return {};
        double n = c["count"].toDouble();
        page["subtitle"] = c["name"].toString() + " · " + QString::number(int(n)) + " 线程";
        lines << line("cpu", "cpu", true, "处理器");
        page["max"] = 100;
        page["legend"] = QVariantList{QVariantMap{{"label", "处理器"}, {"series", "cpu"}}};
        page["axis"] = "每秒一个点, 窗口在后台时变慢 · 悬停看那一刻的值";
        page["value"] = num(c["total"].toDouble() * n, 1) + " / " + QString::number(int(n)) + " 核";
        page["valueSub"] = QString("在忙的核 · 峰值 %1 · 平均 %2 核 · 占 %3%")
                               .arg(pink(num(hx.peak("cpu") / 100 * n, 1) + " 核"))
                               .arg(num(hx.mean("cpu") / 100 * n, 1))
                               .arg(num(c["total"].toDouble() * 100, 0));
        stats << stat("频率", opt(c["ghz"], [](double g) { return num(g, 2); }), " GHz", "所有线程平均")
              << stat("温度", opt(c["temp"], [](double t) { return num(t, 0); }), "°C", "封装温度",
                      levelOf(hx::health::Metric::CpuTemp, c["temp"]))
              << stat("满载线程", QString::number(c["fullThreads"].toInt()), QString(" / %1").arg(int(n)),
                      QString("%1 个几乎闲着").arg(c["idleThreads"].toInt()))
              << stat("负载", num(c["load1"].toDouble(), 2), "",
                      QString("5 分钟 %1 · 15 分钟 %2")
                          .arg(num(c["load5"].toDouble(), 2), num(c["load15"].toDouble(), 2)))
              << stat("进程", QString::number(hx.summary()["procCount"].toInt()), " 个", "正在运行")
              << stat("开机", num(hx.uptime() / 3600.0, 1), " 时", "已开机");
        page["listTitle"] = "最忙的进程";
        page["listDesc"] = "按占用的核排序, 1 核 = 一个线程跑满";
        if (auto *d = hx.data_.get()) {
            std::vector<std::pair<double, int>> busy;
            for (const auto &[pid, p] : d->analysis.snap.procs)
                busy.emplace_back(hx::procs::cpuOf(d->analysis, pid), pid);
            std::sort(busy.rbegin(), busy.rend());
            for (std::size_t i = 0; i < busy.size() && i < 8; ++i) {
                const auto &p = d->analysis.snap.procs.at(busy[i].second);
                const auto &a = d->analysis.attrs.at(busy[i].second);
                list << item(a.rule ? q(std::string(a.rule->title)) : q(std::string(p.info.exeName())),
                             q(a.source.display()), q(hx::format::cores(busy[i].first)),
                             busy[i].first / 100.0 / std::max(n, 1.0));
            }
        }
        info = c["info"].toList();
    } else if (id == "memory") {
        auto m = dev["mem"].toMap();
        if (m.isEmpty())
            return {};
        double total = m["total"].toDouble(), swapTotal = m["swapTotal"].toDouble();
        page["subtitle"] = "共 " + bytes(total) + " · 交换 " + bytes(swapTotal);
        lines << line("swap", "swap", false, "交换") << line("mem", "mem", true, "内存");
        page["max"] = 100;
        page["legend"] = QVariantList{QVariantMap{{"label", "内存"}, {"series", "mem"}},
                                      QVariantMap{{"label", "交换"}, {"series", "swap"}}};
        page["axis"] = "每秒一个点, 窗口在后台时变慢 · 悬停看那一刻的值";
        page["value"] = bytes(m["used"].toDouble()) + " / " + bytes(total);
        page["valueSub"] = QString("已用 · 还能用 %1 · 峰值 %2")
                               .arg(bytes(m["avail"].toDouble()), pink(bytes(hx.peak("mem") / 100 * total)));
        auto [u, uu] = split(bytes(m["used"].toDouble()));
        auto [av, au] = split(bytes(m["avail"].toDouble()));
        auto [s, su] = split(bytes(m["swapUsed"].toDouble()));
        auto [pk, pu] = split(bytes(hx.peak("swap") / 100 * swapTotal));
        auto swapLv = levelOf(hx::health::Metric::SwapOut, m["swapOut"]);
        stats << stat("交换", s, " " + su + " / " + bytes(swapTotal),
                      swapLv >= hx::health::Level::High ? "正在大量换出" : "剩 " + bytes(m["swapFree"].toDouble()),
                      swapLv)
              << stat("已用", u, " " + uu + " / " + bytes(total), "不含缓存")
              << stat("可用", av, " " + au, "含可回收的缓存") << stat("交换峰值", pk, " " + pu, "84 秒内")
              << stat("来源", QString::number(hx.summary()["sourceCount"].toInt()), " 组", "见来源页")
              << stat("进程", QString::number(hx.summary()["procCount"].toInt()), " 个", "正在运行");
        page["listTitle"] = "占用最多";
        page["listDesc"] = "按来源合计内存加交换";
        for (const auto &g : hx.summary()["topGroups"].toList()) {
            auto r = g.toMap();
            list << item(r["label"].toString(), r["kind"].toString(), bytes(r["bytes"].toDouble()),
                         r["frac"].toDouble());
        }
        info = QVariantList{QVariantMap{{"k", "总量"}, {"v", bytes(total)}},
                            QVariantMap{{"k", "交换总量"}, {"v", bytes(swapTotal)}},
                            QVariantMap{{"k", "缓存"}, {"v", bytes(m["cached"].toDouble())}},
                            QVariantMap{{"k", "来自"}, {"v", "/proc/meminfo"}}};
    } else if (id == "gpu" || id == "disk" || id == "network" || id == "battery") {
        auto all = dev[id == "gpu" ? "gpus" : id == "disk" ? "disks" : id == "network" ? "nics" : "bats"].toList();
        if (all.isEmpty())
            return QVariantMap{{"id", id},
                               {"empty", id == "gpu"       ? "没有找到显卡"
                                         : id == "battery" ? "没有电池"
                                                           : "没有找到设备"}};
        for (const auto &x : all)
            tabs << x.toMap()["name"];
        index = std::clamp(index, 0, int(all.size()) - 1);
        auto x = all[index].toMap();
        auto xid = x["id"].toString();
        info = x["info"].toList();
        if (id == "gpu") {
            QString drv;
            for (const auto &kv : info)
                if (kv.toMap()["k"] == "驱动")
                    drv = kv.toMap()["v"].toString();
            page["subtitle"] = x["name"].toString() + " · 驱动 " + drv;
            lines << line("vram:" + xid, "mem", false, "显存") << line("gpu:" + xid, "gpu", true, "显卡");
            page["max"] = 100;
            page["legend"] = QVariantList{QVariantMap{{"label", "使用率 %"}, {"series", "gpu"}},
                                          QVariantMap{{"label", "显存 %"}, {"series", "mem"}}};
            page["axis"] = "每秒一个点, 窗口在后台时变慢 · 悬停看那一刻的值";
            QString busy = x["asleep"].toBool()
                               ? "显卡在休眠"
                               : opt(x["usage"], [](double u) { return "使用率 " + num(u * 100, 0) + "%"; });
            QStringList extra;
            if (x["power"].isValid())
                extra << num(x["power"].toDouble(), 0) + " W";
            if (x["clock"].isValid())
                extra << num(x["clock"].toDouble() / 1e6, 0) + " MHz";
            if (x["temp"].isValid())
                extra << num(x["temp"].toDouble(), 0) + "°C";
            if (x["vramUsed"].isValid()) {
                page["value"] = bytes(x["vramUsed"].toDouble()) + " / " + bytes(x["vramTotal"].toDouble());
                page["valueSub"] = "显存 · " + pink(busy) + (extra.isEmpty() ? "" : " · " + extra.join(" · "));
            } else {
                page["value"] = extra.isEmpty() ? (x["asleep"].toBool() ? "休眠中" : "—") : extra.first();
                page["valueSub"] = busy + (extra.size() > 1 ? " · " + extra.mid(1).join(" · ") : "");
            }
            auto engine = [](const QVariant &v) {
                return !v.isValid() ? QString("—") : v.toDouble() > 0 ? "在用" : "闲着";
            };
            if (x["vramUsed"].isValid()) {
                auto [v, vu] = split(bytes(x["vramUsed"].toDouble()));
                stats << stat("显存", v, " " + vu + " / " + bytes(x["vramTotal"].toDouble()),
                              "剩 " + bytes(x["vramTotal"].toDouble() - x["vramUsed"].toDouble()));
            } else {
                stats << stat("显存", "—", "", "驱动没有给出");
            }
            stats << stat("温度", opt(x["temp"], [](double t) { return num(t, 0); }), "°C",
                          QString("84 秒内最高 %1°C").arg(num(hx.peak("gtemp:" + xid), 0)))
                  << stat("功耗", opt(x["power"], [](double p) { return num(p, 1); }), " W",
                          QString("峰值 %1 W").arg(num(hx.peak("gpow:" + xid), 1)))
                  << stat("核心频率", opt(x["clock"], [](double c) { return num(c / 1e6, 0); }), " MHz",
                          opt(x["vramClock"], [](double c) { return "显存 " + num(c / 1e6, 0) + " MHz"; }))
                  << stat("视频编码", engine(x["encode"]), "",
                          opt(x["encode"], [](double e) { return "引擎占用 " + num(e * 100, 0) + "%"; }))
                  << stat("视频解码", engine(x["decode"]), "",
                          opt(x["decode"], [](double e) { return "引擎占用 " + num(e * 100, 0) + "%"; }));
            page["listTitle"] = "各项占用";
            page["listDesc"] = "驱动给出的数字";
            if (x["vramUsed"].isValid())
                list << item("显存", "共 " + bytes(x["vramTotal"].toDouble()), bytes(x["vramUsed"].toDouble()),
                             x["vramUsed"].toDouble() / std::max(1.0, x["vramTotal"].toDouble()));
            if (x["power"].isValid())
                list << item("功耗", QString("84 秒内最高 %1 W").arg(num(hx.peak("gpow:" + xid), 0)),
                             num(x["power"].toDouble(), 1) + " W");
            list << item("使用率",
                         opt(x["clock"], [](double c) { return "图形和计算 · 核心 " + num(c / 1e6, 0) + " MHz"; }),
                         opt(x["usage"], [](double u) { return num(u * 100, 0) + "%"; }), x["usage"].toDouble());
        } else if (id == "disk") {
            page["subtitle"] = "/dev/" + xid + " · " + x["kind"].toString();
            lines << line("dw:" + xid, "swap", false, "写入") << line("dr:" + xid, "disk", true, "读取");
            page["legend"] = QVariantList{QVariantMap{{"label", "读"}, {"series", "disk"}},
                                          QVariantMap{{"label", "写"}, {"series", "swap"}}};
            page["axis"] = "每秒一个点, 纵轴随最大值 · 悬停看那一刻的值";
            page["rate"] = true;
            double total = 0, used = 0, avail = 0;
            int nfs = 0;
            for (const auto &f : dev["fs"].toList()) {
                auto fm = f.toMap();
                if (!fm["device"].toString().startsWith("/dev/" + xid))
                    continue;
                ++nfs;
                total += fm["total"].toDouble();
                used += fm["used"].toDouble();
                avail += fm["avail"].toDouble();
                list << item(fm["mount"].toString(), fm["device"].toString() + " · " + fm["type"].toString(),
                             "剩 " + bytes(fm["avail"].toDouble()),
                             fm["used"].toDouble() / std::max(1.0, fm["total"].toDouble()));
            }
            QString busyText = opt(x["busy"], [](double b) { return " · 忙碌 " + num(b * 100, 0) + "% 的时间"; });
            if (!x["busy"].isValid())
                busyText.clear();
            page["value"] = "读 " + rate(x["a"].toDouble()) + " · 写 " + rate(x["b"].toDouble());
            page["valueSub"] = "现在的读写 · 剩 " + pink(bytes(avail)) + busyText;
            auto [r, ru] = split(rate(x["a"].toDouble()));
            auto [w, wu] = split(rate(x["b"].toDouble()));
            auto [av, au] = split(bytes(avail));
            auto [us, uu] = split(bytes(used));
            auto [ra, rau] = split(bytes(x["totalA"].toDouble()));
            auto [wa, wau] = split(bytes(x["totalB"].toDouble()));
            stats << stat("读", r, " " + ru, "峰值 " + rate(hx.peak("dr:" + xid)))
                  << stat("写", w, " " + wu, "峰值 " + rate(hx.peak("dw:" + xid)))
                  << stat("剩余", av, " " + au,
                          opt(x["busy"], [](double b) { return "忙碌 " + num(b * 100, 0) + "% 的时间"; }),
                          total > 0 ? hx::health::classify(hx::health::Metric::FsAvail, avail / total)
                                    : hx::health::Level::Normal)
                  << stat("已用", us, " " + uu + " / " + bytes(total), QString("%1 个文件系统").arg(nfs))
                  << stat("读过", ra, " " + rau, "开机以来") << stat("写过", wa, " " + wau, "开机以来");
            page["listTitle"] = "上面的文件系统";
            page["listDesc"] = "挂载点和用量";
        } else if (id == "network") {
            page["subtitle"] = x["name"].toString() + " · " + x["kind"].toString();
            lines << line("tx:" + xid, "swap", false, "上传") << line("rx:" + xid, "net", true, "下载");
            page["legend"] = QVariantList{QVariantMap{{"label", "下行"}, {"series", "net"}},
                                          QVariantMap{{"label", "上行"}, {"series", "swap"}}};
            page["axis"] = "每秒一个点, 纵轴随最大值 · 悬停看那一刻的值";
            page["rate"] = true;
            page["value"] = rate(x["a"].toDouble());
            page["valueSub"] = "下行 · 上行 " + pink(rate(x["b"].toDouble()));
            auto [r, ru] = split(rate(x["a"].toDouble()));
            auto [t, tu] = split(rate(x["b"].toDouble()));
            auto [ra, rau] = split(bytes(x["totalA"].toDouble()));
            auto [ta, tau] = split(bytes(x["totalB"].toDouble()));
            auto [mv, mu] = split(rate(hx.mean("rx:" + xid)));
            stats << stat("下行", r, " " + ru, "峰值 " + rate(hx.peak("rx:" + xid)))
                  << stat("上行", t, " " + tu, "峰值 " + rate(hx.peak("tx:" + xid)))
                  << stat("收到", ra, " " + rau, "开机以来") << stat("发出", ta, " " + tau, "开机以来")
                  << stat("平均下行", mv, " " + mu, "84 秒内")
                  << stat("网卡", QString::number(all.size()), " 块", "不含虚拟网卡");
            page["listTitle"] = "所有网卡";
            page["listDesc"] = "下行速度";
            for (const auto &nic : all) {
                auto nm = nic.toMap();
                list << item(nm["name"].toString() + " · " + nm["kind"].toString(), "上行 " + rate(nm["b"].toDouble()),
                             rate(nm["a"].toDouble()));
            }
        } else {
            auto left = timeLeft(x);
            page["subtitle"] = x["name"].toString() + " · " + x["state"].toString();
            lines << line("bat:" + xid, "bat", true, "电量");
            page["max"] = 100;
            page["legend"] = QVariantList{QVariantMap{{"label", "电量"}, {"series", "bat"}}};
            page["axis"] = "每秒一个点 · 悬停看那一刻的电量";
            auto pct = opt(x["charge"], [](double c) { return num(c * 100, 0) + "%"; });
            if (x["energy"].isValid() && x["energyFull"].isValid()) {
                page["value"] = num(x["energy"].toDouble(), 1) + " / " + num(x["energyFull"].toDouble(), 1) + " Wh";
                page["valueSub"] = "剩余电量 · " + pink(opt(x["power"], [](double p) { return num(p, 1) + " W"; })) +
                                   (left.isEmpty() ? "" : " · " + left) + " · " + pct;
            } else {
                page["value"] = pct;
                page["valueSub"] = "电量 · " + x["state"].toString() + (left.isEmpty() ? "" : " · " + left);
            }
            double p = x["power"].toDouble();
            stats << stat("剩余", opt(x["energy"], [](double e) { return num(e, 1); }),
                          " / " + opt(x["energyFull"], [](double f) { return num(f, 1); }) + " Wh",
                          x["state"].toString() + " · " + pct)
                  << stat(x["charging"].toBool() ? "充满还要" : "还能用", left.isEmpty() ? "—" : left, "",
                          "按现在的功率估算")
                  << stat("功率", opt(x["power"], [](double v) { return num(v, 1); }), " W",
                          !x["power"].isValid() || p < 0.1 ? "没有充放电"
                          : x["charging"].toBool()         ? "在充电"
                                                           : "在放电")
                  << stat("满电容量", opt(x["energyFull"], [](double f) { return num(f, 1); }), " Wh",
                          opt(x["health"], [](double h) { return "设计容量的 " + num(h * 100, 0) + "%"; }))
                  << stat("接电", x["charging"].toBool() ? "是" : "否", "", "")
                  << stat("电池", QString::number(all.size()), " 块", "");
            page["listTitle"] = "状态";
            page["listDesc"] = "电源管理给出的数字";
            list << item("剩余电量", x["state"].toString() + " · " + pct,
                         opt(x["energy"], [](double e) { return num(e, 1) + " Wh"; }), x["charge"].toDouble())
                 << item("满电容量", opt(x["health"], [](double h) { return "设计容量的 " + num(h * 100, 0) + "%"; }),
                         opt(x["energyFull"], [](double f) { return num(f, 1) + " Wh"; }), x["health"].toDouble());
        }
    }
    page["tabs"] = tabs;
    page["index"] = index;
    page["lines"] = lines;
    page["stats"] = stats;
    page["list"] = list;
    page["info"] = info;
    return page;
}

QVariantMap Hx::devicePage(const QString &id, int index) const {
    return devicePageFor(*this, id, index);
}
