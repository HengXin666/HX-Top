#include "Hx.h"

#include <QClipboard>
#include <QDateTime>
#include <QDesktopServices>
#include <QGuiApplication>
#include <QIcon>
#include <QUrl>
#include <pthread.h>

#include "core/collector.h"
#include "core/desktop.h"
#include "core/format.h"
#include "core/health.h"
#include "core/history/recorder.h"
#include "core/machine.h"
#include "core/ports.h"
#include "core/storage/suggest.h"

namespace {

constexpr int kHistory = 85;
constexpr int kTickMs = 1000;

qint64 nowMs() {
    return QDateTime::currentMSecsSinceEpoch();
}

QString q(const std::string &s) {
    return QString::fromStdString(s);
}

QVariantList infoList(const hx::devices::Info &info) {
    QVariantList out;
    if (info)
        for (const auto &[k, v] : *info)
            out.push_back(QVariantMap{{"k", q(k)}, {"v", q(v)}});
    return out;
}

} // namespace

Hx::Hx(QObject *parent) : QObject(parent) {
    worker_ = std::jthread([this](std::stop_token st) { loop(st); });
}

Hx::~Hx() {
    worker_.request_stop();
    cv_.notify_all();
    if (worker_.joinable())
        worker_.join();
}

void Hx::loop(std::stop_token st) {
    pthread_setname_np(pthread_self(), "hx-gather");
    hx::devices::Worker devices;
    // CPU/memory history and Top snapshots on disk, written from this thread (core/history)
    hx::history::Recorder recorder(hx::history::dir());
    const double spikeAt = hx::health::threshold(hx::health::Metric::CpuBusy).high;
    std::optional<hx::Collector> collector;
    hx::origin::RepoCache repos;
    std::map<int, std::vector<std::uint16_t>> ports;
    std::vector<hx::problems::CrashGroup> crashes;
    std::chrono::steady_clock::time_point portsAt{}, crashesAt{};
    bool firstPorts = true, firstCrashes = true;
    std::uint64_t n = 0;
    while (!st.stop_requested()) {
        auto f = std::make_shared<Frame>();
        f->dev = devices.sample();
        if (f->dev.cpu && f->dev.mem)
            recorder.tick(nowMs(), f->dev.cpu->total, int(f->dev.cpu->threads.size()), f->dev.mem->used(),
                          f->dev.mem->total, spikeAt);
        // the process analysis runs every 3rd tick while a page lists processes, every 15th for the sidebar
        int every = want_.load() ? 3 : 15;
        if (n % every == 0) {
            if (!collector) {
                // a first sample so CPU rates exist on the very first render
                collector.emplace();
                collector->sample();
                std::this_thread::sleep_for(std::chrono::milliseconds(400));
            }
            auto snap = collector->sample();
            auto now = std::chrono::steady_clock::now();
            if (firstPorts || now - portsAt >= std::chrono::seconds(30)) {
                std::vector<int> own;
                for (const auto &[pid, p] : snap.procs)
                    if (p.info.uid == snap.ownUid)
                        own.push_back(pid);
                ports = hx::ports::byPid(own);
                portsAt = now;
                firstPorts = false;
            }
            if (firstCrashes || now - crashesAt >= std::chrono::seconds(60)) {
                crashes = hx::problems::readCrashes();
                crashesAt = now;
                firstCrashes = false;
            }
            auto d = std::make_shared<HxData>();
            d->analysis = hx::Analysis::withPorts(std::move(snap), repos, ports);
            d->problems = hx::problems::detect(d->analysis.snap, d->analysis.attrs, crashes);
            f->hx = std::move(d);
        }
        ++n;
        QMetaObject::invokeMethod(this, [this, f] { apply(f); });
        // slower in the background, nearly stopped when hidden
        int factor = state_.load() == 2 ? 10 : state_.load() == 1 ? 3 : 1;
        std::unique_lock lk(mu_);
        cv_.wait_for(lk, st, std::chrono::milliseconds(kTickMs * factor), [&] { return go_; });
        if (go_) {
            go_ = false;
            n = 0;
        }
    }
}

void Hx::setWantProcesses(bool on) {
    if (on == wantProcesses_)
        return;
    wantProcesses_ = on;
    want_ = on;
    if (on) {
        // a page that lists processes wants fresh ones now
        std::lock_guard lk(mu_);
        go_ = true;
        cv_.notify_all();
    }
    emit wantProcessesChanged();
}

void Hx::setWindowState(int s) {
    if (s == windowState_)
        return;
    windowState_ = s;
    state_ = s;
    awaySince_ = s == 0 ? 0 : (awaySince_ ? awaySince_ : nowMs());
    emit windowStateChanged();
}

void Hx::push(const QString &key, double v) {
    auto &d = hist_[key];
    d.push_back(v);
    while (d.size() > kHistory)
        d.pop_front();
}

QVariantList Hx::series(const QString &key) const {
    QVariantList out;
    if (auto it = hist_.find(key); it != hist_.end())
        for (double v : it->second)
            out.push_back(v);
    return out;
}

const std::deque<double> &Hx::history(const QString &key) const {
    static const std::deque<double> none;
    auto it = hist_.find(key);
    return it == hist_.end() ? none : it->second;
}

double Hx::peak(const QString &key) const {
    double m = 0;
    if (auto it = hist_.find(key); it != hist_.end())
        for (double v : it->second)
            m = std::max(m, v);
    return m;
}

double Hx::mean(const QString &key) const {
    auto it = hist_.find(key);
    if (it == hist_.end() || it->second.empty())
        return 0;
    double s = 0;
    for (double v : it->second)
        s += v;
    return s / double(it->second.size());
}

double Hx::uptime() const {
    return hx::machine::uptimeSecs().value_or(0);
}

void Hx::apply(std::shared_ptr<Frame> f) {
    devices_ = std::move(f->dev);
    const auto &d = devices_;
    times_.push_back(nowMs());
    while (times_.size() > kHistory)
        times_.pop_front();
    if (d.cpu)
        push("cpu", d.cpu->total * 100.0);
    if (d.mem) {
        push("mem", double(d.mem->used()) / double(std::max<std::uint64_t>(d.mem->total, 1)) * 100.0);
        push("swap", double(d.mem->swapUsed()) / double(std::max<std::uint64_t>(d.mem->swapTotal, 1)) * 100.0);
    }
    double busiest = -1;
    for (const auto &g : d.gpus) {
        auto id = q(g.id);
        double u = g.usage.value_or(0) * 100.0;
        busiest = std::max(busiest, u);
        push("gpu:" + id, u);
        if (g.vramUsed && g.vramTotal)
            push("vram:" + id, double(*g.vramUsed) / double(std::max<std::uint64_t>(*g.vramTotal, 1)) * 100.0);
        push("gtemp:" + id, g.temp.value_or(0));
        push("gpow:" + id, g.power.value_or(0));
    }
    if (busiest >= 0)
        push("gpu", busiest);
    double diskIo = 0;
    for (const auto &x : d.disks) {
        push("dr:" + q(x.id), x.a);
        push("dw:" + q(x.id), x.b);
        diskIo += x.a + x.b;
    }
    push("disk", diskIo);
    double rx = 0, tx = 0;
    for (const auto &x : d.nics) {
        push("rx:" + q(x.id), x.a);
        push("tx:" + q(x.id), x.b);
        rx += x.a;
        tx += x.b;
    }
    push("rx", rx);
    push("tx", tx);
    push("net", rx + tx);
    for (const auto &b : d.bats)
        push("bat:" + q(b.id), b.charge.value_or(0) * 100.0);
    if (!d.bats.empty())
        push("bat", d.bats[0].charge.value_or(0) * 100.0);
    if (d.cpu && d.cpu->temp)
        push("ctemp", *d.cpu->temp);
    // the first frame has no earlier reading to take CPU and I/O rates from: it would start every line (and the
    // hover readout) at a false 0, so the history starts with the second frame
    if (times_.size() == 1 && d.cpu && d.cpu->total == 0) {
        times_.clear();
        hist_.clear();
    }
    bool fresh = bool(f->hx);
    if (fresh)
        data_ = f->hx;
    buildDev();
    buildHealth();
    if (fresh) {
        buildSummary();
        if (wantProcesses_) {
            buildProcRows();
            buildOriginRows();
            buildAppRows();
        }
        emit analysisChanged();
    }
    updateMood();
    emit tick();
}

void Hx::buildDev() {
    const auto &d = devices_;
    QVariantMap m;
    if (d.cpu) {
        QVariantList threads;
        int idle = 0, full = 0;
        for (double t : d.cpu->threads) {
            threads.push_back(t);
            idle += t < 0.05;
            full += t > 0.9;
        }
        m["cpu"] = QVariantMap{{"total", d.cpu->total},
                               {"cores", d.cpu->total * double(d.cpu->threads.size())},
                               {"threads", threads},
                               {"count", int(d.cpu->threads.size())},
                               {"idleThreads", idle},
                               {"fullThreads", full},
                               {"ghz", d.cpu->ghz ? QVariant(*d.cpu->ghz) : QVariant()},
                               {"temp", d.cpu->temp ? QVariant(*d.cpu->temp) : QVariant()},
                               {"load1", d.cpu->load1},
                               {"load5", d.cpu->load5},
                               {"load15", d.cpu->load15},
                               {"name", q(d.cpu->name)},
                               {"info", infoList(d.cpu->info)}};
    }
    if (d.mem)
        m["mem"] = QVariantMap{{"total", double(d.mem->total)},         {"used", double(d.mem->used())},
                               {"avail", double(d.mem->avail)},         {"swapTotal", double(d.mem->swapTotal)},
                               {"swapUsed", double(d.mem->swapUsed())}, {"swapFree", double(d.mem->swapFree)},
                               {"cached", double(d.mem->cached)},       {"swapOut", d.mem->swapOutRate}};
    QVariantList gpus;
    for (const auto &g : d.gpus) {
        auto opt = [](const std::optional<double> &v) { return v ? QVariant(*v) : QVariant(); };
        gpus.push_back(QVariantMap{{"id", q(g.id)},
                                   {"name", q(g.name)},
                                   {"usage", opt(g.usage)},
                                   {"vramUsed", g.vramUsed ? QVariant(double(*g.vramUsed)) : QVariant()},
                                   {"vramTotal", g.vramTotal ? QVariant(double(*g.vramTotal)) : QVariant()},
                                   {"temp", opt(g.temp)},
                                   {"power", opt(g.power)},
                                   {"clock", opt(g.clock)},
                                   {"vramClock", opt(g.vramClock)},
                                   {"encode", opt(g.encode)},
                                   {"decode", opt(g.decode)},
                                   {"asleep", g.asleep},
                                   {"info", infoList(g.info)}});
    }
    m["gpus"] = gpus;
    auto io = [&](const std::vector<hx::devices::IoSample> &list) {
        QVariantList out;
        for (const auto &x : list)
            out.push_back(QVariantMap{{"id", q(x.id)},
                                      {"name", q(x.name)},
                                      {"kind", q(x.kind)},
                                      {"a", x.a},
                                      {"b", x.b},
                                      {"totalA", double(x.totalA)},
                                      {"totalB", double(x.totalB)},
                                      {"busy", x.busy ? QVariant(*x.busy) : QVariant()},
                                      {"capacity", x.capacity ? QVariant(double(*x.capacity)) : QVariant()},
                                      {"info", infoList(x.info)}});
        return out;
    };
    m["disks"] = io(d.disks);
    m["nics"] = io(d.nics);
    QVariantList bats;
    for (const auto &b : d.bats) {
        auto opt = [](const std::optional<double> &v) { return v ? QVariant(*v) : QVariant(); };
        bats.push_back(QVariantMap{{"id", q(b.id)},
                                   {"name", q(b.name)},
                                   {"charge", opt(b.charge)},
                                   {"power", opt(b.power)},
                                   {"health", opt(b.health)},
                                   {"energy", opt(b.energy)},
                                   {"energyFull", opt(b.energyFull)},
                                   {"state", q(b.state)},
                                   {"charging", b.charging},
                                   {"info", infoList(b.info)}});
    }
    m["bats"] = bats;
    QVariantList fs;
    QVariantMap homeFs;
    auto home = hx::storage::home();
    const hx::storage::Filesystem *hf = d.fs && home ? hx::storage::containing(*d.fs, *home) : nullptr;
    if (d.fs)
        for (const auto &f : *d.fs) {
            QVariantMap e{{"device", q(f.device)},    {"mount", q(f.mount)},    {"type", q(f.fsType)},
                          {"total", double(f.total)}, {"used", double(f.used)}, {"avail", double(f.avail)},
                          {"full", f.isFull()},       {"system", f.isSystem()}};
            fs.push_back(e);
            if (&f == hf)
                homeFs = e;
        }
    m["fs"] = fs;
    m["home"] = homeFs;
    dev_ = m;

    QVariantMap b = badges_;
    if (d.cpu)
        b["cpu"] = q(hx::format::cores(d.cpu->total * double(d.cpu->threads.size()) * 100.0));
    if (d.mem)
        b["memory"] = q(hx::format::bytes(d.mem->used()));
    if (!d.gpus.empty()) {
        const auto &g = d.gpus.back();
        b["gpu"] = g.vramUsed ? q(hx::format::bytes(*g.vramUsed)) : QString(g.asleep ? "休眠" : "—");
    }
    auto rate = [](double v) { return q(hx::format::bytes(std::uint64_t(v))) + "/s"; };
    double diskIo = 0, net = 0;
    for (const auto &x : d.disks)
        diskIo += x.a + x.b;
    for (const auto &x : d.nics)
        net += x.a + x.b;
    b["disk"] = rate(diskIo);
    b["network"] = rate(net);
    if (!d.bats.empty() && d.bats[0].energy)
        b["battery"] = QString::number(int(std::round(*d.bats[0].energy))) + " Wh";
    if (hf)
        b["storage"] = "剩 " + q(hx::format::bytes(hf->avail));
    badges_ = b;
}

void Hx::flash(const QString &mood, const QString &why, int secs) {
    flashMood_ = mood;
    flashWhy_ = why;
    flashUntil_ = nowMs() + qint64(secs) * 1000;
    updateMood();
}

QString Hx::iconFor(const QStringList &hints) {
    auto key = hints.join('|');
    if (auto it = icons_.find(key); it != icons_.end())
        return *it;
    QString found;
    for (const auto &h : hints) {
        if (auto ic = hx::desktop::desktopIcon(h.toStdString())) {
            auto name = q(*ic);
            if (name.startsWith('/') || QIcon::hasThemeIcon(name)) {
                found = name;
                break;
            }
        }
        for (const auto &c : hx::desktop::candidates(h.toStdString()))
            if (QIcon::hasThemeIcon(q(c))) {
                found = q(c);
                break;
            }
        if (!found.isEmpty())
            break;
    }
    icons_.insert(key, found);
    return found;
}

QString Hx::monogram(const QString &name, int letters) const {
    return q(hx::desktop::monogram(name.toStdString(), letters));
}

void Hx::copyText(const QString &text) const {
    QGuiApplication::clipboard()->setText(text);
}

void Hx::openFolder(const QString &path) const {
    QDesktopServices::openUrl(QUrl::fromLocalFile(path));
}
