#include "StorageService.h"

#include <QDesktopServices>
#include <QElapsedTimer>
#include <QUrl>
#include <algorithm>
#include <chrono>
#include <thread>

#include "core/format.h"

namespace {
QString q(const std::string &s) {
    return QString::fromStdString(s);
}
QString q(std::string_view s) {
    return QString::fromUtf8(s.data(), qsizetype(s.size()));
}
QString bytes(std::uint64_t b) {
    return q(hx::format::bytes(b));
}
} // namespace

using namespace hx::storage;

StorageService::StorageService(QObject *parent) : QObject(parent) {
    timer_.setInterval(250);
    connect(&timer_, &QTimer::timeout, this, &StorageService::poll);
}

StorageService::~StorageService() {
    release();
}

QString StorageService::home() const {
    return q(hx::storage::home().value_or(""));
}

void StorageService::scan() {
    release();
    std::string err;
    auto h = hx::storage::home();
    scan_ = h ? Scan::start(*h, 20, &err) : nullptr;
    if (!scan_) {
        note_ = QString("扫描不了 %1: %2").arg(q(h.value_or("~")), q(err));
        emit changed();
        return;
    }
    state_ = "scanning";
    note_.clear();
    timer_.start();
    poll();
}

void StorageService::cancel() {
    if (scan_)
        scan_->cancel();
}

void StorageService::release() {
    timer_.stop();
    ++generation_;
    scan_.reset();
    tree_.reset();
    suggestions_.clear();
    groups_.clear();
    selection_.clear();
    expanded_.clear();
    categories_.clear();
    children_.clear();
    crumbs_.clear();
    suggesting_ = false;
    state_ = "idle";
    progress_.clear();
    // a clean that is still running keeps going and reports through a toast; a finished result is dropped
    if (cleanState_ == "done") {
        cleanState_ = "idle";
        cleanResult_.clear();
        emit cleanChanged();
    }
    emit changed();
}

void StorageService::poll() {
    if (!scan_)
        return;
    auto p = scan_->progress();
    std::sort(p.top.begin(), p.top.end(), [](auto &a, auto &b) { return a.second > b.second; });
    QVariantList top;
    double max = p.top.empty() ? 1 : double(std::max<std::uint64_t>(p.top[0].second, 1));
    for (std::size_t i = 0; i < p.top.size() && i < 12; ++i)
        top.push_back(QVariantMap{
            {"name", q(p.top[i].first)}, {"bytes", double(p.top[i].second)}, {"frac", double(p.top[i].second) / max}});
    progress_ = QVariantMap{{"bytes", double(p.bytes)},
                            {"files", double(p.files)},
                            {"text", QString("扫描中… %1 · %2 个文件").arg(bytes(p.bytes)).arg(p.files)},
                            {"top", top}};
    emit changed();
    if (scan_->isFinished())
        finish();
}

void StorageService::finish() {
    timer_.stop();
    tree_ = std::make_shared<Tree>(scan_->join());
    scan_.reset();
    state_ = "done";
    const auto &s = tree_->stats;
    summary_ =
        QString("%1 · %2 个文件 · %3 秒").arg(bytes(s.bytes)).arg(s.files).arg(double(s.elapsedMs) / 1000.0, 0, 'f', 1);
    if (s.errors)
        summary_ += QString(" · %1 处无权限").arg(s.errors);
    if (s.cancelled)
        summary_ += " · 已停止";
    dir_ = 0;
    listDir();
    suggesting_ = true;
    emit changed();
    // git checks on worktrees can take a moment, so suggestions are worked out off the GUI thread
    auto tree = tree_;
    int gen = generation_;
    auto h = hx::storage::home().value_or("");
    std::thread([this, tree, gen, h] {
        auto list = suggest(tree.get(), h);
        QMetaObject::invokeMethod(this, [this, gen, list = std::move(list)]() mutable {
            if (gen != generation_)
                return;
            suggestions_ = std::move(list);
            suggesting_ = false;
            rebuild();
            emit changed();
            demoStep();
        });
    }).detach();
}

void StorageService::listDir() {
    children_.clear();
    crumbs_.clear();
    if (!tree_)
        return;
    const auto &parent = tree_->node(dir_);
    double total = double(std::max<std::uint64_t>(parent.total, 1));
    int shown = 0;
    tree_->forEachChild(dir_, [&](std::uint32_t c) {
        if (shown++ >= 40)
            return;
        const auto &n = tree_->node(c);
        children_.push_back(QVariantMap{{"id", int(c)},
                                        {"name", q(hx::format::lossy(n.name))},
                                        {"bytes", double(n.total)},
                                        {"files", double(n.allFiles)},
                                        {"frac", double(n.total) / total},
                                        {"path", q(tree_->path(c))},
                                        {"unreadable", n.unreadable},
                                        {"hasChildren", n.firstChild != kNone}});
    });
    for (auto id : tree_->ancestry(dir_))
        crumbs_.push_back(
            QVariantMap{{"id", int(id)},
                        {"name", id == 0 ? QString("主目录") : q(hx::format::lossy(tree_->node(id).name))},
                        {"bytes", double(tree_->node(id).total)}});
}

void StorageService::enter(int id) {
    if (!tree_ || id < 0 || std::size_t(id) >= tree_->nodes.size())
        return;
    dir_ = std::uint32_t(id);
    listDir();
    emit changed();
}

void StorageService::up() {
    if (tree_ && dir_ != 0)
        enter(int(tree_->node(dir_).parent));
}

QVariantMap StorageService::itemMap(const Suggestion &s) const {
    QString path = q(s.path);
    if (auto h = home(); !h.isEmpty() && path.startsWith(h))
        path = "~" + path.mid(h.size());
    return QVariantMap{{"id", q(s.id)},
                       {"title", q(s.rule->title)},
                       {"what", q(s.rule->what)},
                       {"path", path},
                       {"fullPath", q(s.path)},
                       {"bytes", double(s.bytes)},
                       {"risk", q(riskKey(s.rule->risk))},
                       {"riskLabel", q(riskLabel(s.rule->risk))},
                       {"back", s.rule->infoOnly      ? "需要管理员"
                                : s.rule->regenerable ? "会自己回来"
                                                      : "删了不会回来"},
                       {"infoOnly", s.rule->infoOnly},
                       {"note", s.note ? q(*s.note) : QString()},
                       {"selected", selection_.contains(s.id)}};
}

// the grouped list QML shows: categories (folded unless opened) with their rules and items, and what is picked in each
void StorageService::rebuild() {
    groups_ = groupSuggestions(suggestions_);
    categories_.clear();
    for (const auto &g : groups_) {
        auto key = q(categoryKey(g.category));
        bool open = expanded_.contains(key);
        auto all = g.items();
        QVariantList rules;
        for (const auto &r : g.rules) {
            QVariantList items;
            if (open)
                for (auto i : r.items)
                    items.push_back(itemMap(suggestions_[i]));
            rules.push_back(QVariantMap{{"id", q(r.rule->id)},
                                        {"title", q(r.rule->title)},
                                        {"what", q(r.rule->what)},
                                        {"count", int(r.items.size())},
                                        {"bytes", double(r.bytes)},
                                        {"infoOnly", r.rule->infoOnly},
                                        {"check", q(checkKey(selection_.state(suggestions_, r.items)))},
                                        {"items", items}});
        }
        categories_.push_back(QVariantMap{{"key", key},
                                          {"label", q(categoryLabel(g.category))},
                                          {"total", double(g.bytes)},
                                          {"count", int(g.count)},
                                          {"selectable", int(g.selectable)},
                                          {"expanded", open},
                                          {"check", q(checkKey(selection_.state(suggestions_, all)))},
                                          {"pickedCount", int(selection_.count(suggestions_, all))},
                                          {"pickedBytes", double(selection_.bytes(suggestions_, all))},
                                          {"rules", rules}});
    }
}

int StorageService::selectableCount() const {
    int n = 0;
    for (const auto &g : groups_)
        n += int(g.selectable);
    return n;
}

int StorageService::pickedPermanentOnly() const {
    int n = 0;
    for (const auto &s : selection_.picked(suggestions_))
        n += !s.rule->trashOk;
    return n;
}

QString StorageService::allState() const {
    std::vector<std::size_t> all(suggestions_.size());
    for (std::size_t i = 0; i < all.size(); ++i)
        all[i] = i;
    return q(checkKey(selection_.state(suggestions_, all)));
}

void StorageService::toggle(const QString &id) {
    if (cleanState_ == "cleaning")
        return;
    for (const auto &s : suggestions_)
        if (q(s.id) == id && selection_.toggle(s)) {
            rebuild();
            emit changed();
            return;
        }
}

void StorageService::toggleExpanded(const QString &category) {
    if (!expanded_.remove(category))
        expanded_.insert(category);
    rebuild();
    emit changed();
}

void StorageService::setCategory(const QString &category, bool on) {
    if (cleanState_ == "cleaning")
        return;
    for (const auto &g : groups_)
        if (q(categoryKey(g.category)) == category)
            selection_.set(suggestions_, g.items(), on);
    rebuild();
    emit changed();
}

void StorageService::setRule(const QString &category, const QString &rule, bool on) {
    if (cleanState_ == "cleaning")
        return;
    for (const auto &g : groups_)
        if (q(categoryKey(g.category)) == category)
            for (const auto &r : g.rules)
                if (q(r.rule->id) == rule)
                    selection_.set(suggestions_, r.items, on);
    rebuild();
    emit changed();
}

void StorageService::selectAll(bool on) {
    if (cleanState_ == "cleaning")
        return;
    selection_.setAll(suggestions_, on);
    rebuild();
    emit changed();
}

QVariantList StorageService::selectedItems() const {
    QVariantList out;
    for (const auto &s : selection_.picked(suggestions_))
        out.push_back(itemMap(s));
    return out;
}

void StorageService::clean(bool permanent) {
    if (cleanState_ == "cleaning")
        return;
    auto env = Env::fromSystem();
    if (!env) {
        emit toast("读不到主目录, 没动");
        return;
    }
    auto picked = selection_.picked(suggestions_);
    if (picked.empty())
        return;
    auto mode = permanent ? Mode::Permanent : Mode::Trash;
    std::uint64_t total = 0;
    for (const auto &s : picked)
        total += s.bytes;
    cleanState_ = "cleaning";
    cleanResult_.clear();
    cleanProgress_ = QVariantMap{{"done", 0},
                                 {"total", int(picked.size())},
                                 {"bytesDone", 0.0},
                                 {"bytesTotal", double(total)},
                                 {"freed", 0.0},
                                 {"problems", 0},
                                 {"current", QString()},
                                 {"mode", permanent ? "permanent" : "trash"}};
    cancelClean_ = std::make_shared<std::atomic<bool>>(false);
    emit cleanChanged();
    // headless screenshots slow each item down so the bar can be seen; never set otherwise
    int paceMs = qEnvironmentVariableIntValue("HX_TOP_CLEAN_PACE_MS");
    auto cancel = cancelClean_;
    QString homeDir = home();
    std::thread([this, picked, mode, env = *env, cancel, paceMs, homeDir, permanent] {
        QElapsedTimer clock;
        clock.start();
        qint64 lastPost = -1000;
        CleanControl ctl;
        ctl.cancel = cancel.get();
        ctl.onProgress = [&](const CleanProgress &p) {
            if (paceMs > 0 && !p.current.empty())
                std::this_thread::sleep_for(std::chrono::milliseconds(paceMs));
            // at most ~12 updates a second reach the GUI thread
            if (!p.current.empty() && clock.elapsed() - lastPost < 80)
                return;
            lastPost = clock.elapsed();
            QString cur = q(p.current);
            if (!homeDir.isEmpty() && cur.startsWith(homeDir))
                cur = "~" + cur.mid(homeDir.size());
            QVariantMap m{{"done", int(p.done)},
                          {"total", int(p.total)},
                          {"bytesDone", double(p.bytesDone)},
                          {"bytesTotal", double(p.bytesTotal)},
                          {"freed", double(p.freed)},
                          {"problems", int(p.problems)},
                          {"current", cur},
                          {"mode", permanent ? "permanent" : "trash"}};
            QMetaObject::invokeMethod(this, [this, m] {
                if (cleanState_ != "cleaning")
                    return;
                cleanProgress_ = m;
                emit cleanChanged();
            });
        };
        auto r = hx::storage::clean(picked, mode, env, ctl);
        double secs = double(clock.elapsed()) / 1000.0;
        QMetaObject::invokeMethod(this, [this, r, mode, secs, homeDir] {
            auto shortPath = [&](const std::string &p) {
                QString s = q(p);
                return !homeDir.isEmpty() && s.startsWith(homeDir) ? "~" + s.mid(homeDir.size()) : s;
            };
            QString verb = mode == Mode::Trash ? "移到回收站" : "永久删除";
            QString msg = QString("%1 %2 项, 共 %3").arg(verb).arg(r.removed.size()).arg(bytes(r.freed()));
            auto skipped = r.refused.size() + r.failed.size();
            QVariantList issues;
            for (auto *list : {&r.refused, &r.failed})
                for (const auto &[p, why] : *list)
                    if (issues.size() < 6)
                        issues.push_back(QVariantMap{{"path", shortPath(p)}, {"why", q(why)}});
            if (skipped) {
                const auto &first = r.refused.empty() ? r.failed[0] : r.refused[0];
                msg += QString("; %1 项没动 (%2: %3)").arg(skipped).arg(shortPath(first.first), q(first.second));
            }
            if (r.cancelled)
                msg += QString("; 停下了, %1 项没处理").arg(r.skipped.size());
            for (const auto &rm : r.removed)
                std::erase_if(suggestions_, [&](const Suggestion &s) { return s.path == rm.path; });
            selection_.retain(suggestions_);
            cleanResult_ = QVariantMap{{"verb", verb},
                                       {"removed", int(r.removed.size())},
                                       {"freed", double(r.freed())},
                                       {"untouched", int(skipped)},
                                       {"skipped", int(r.skipped.size())},
                                       {"cancelled", r.cancelled},
                                       {"issues", issues},
                                       {"secs", secs},
                                       {"trash", mode == Mode::Trash}};
            cleanState_ = "done";
            cancelClean_.reset();
            if (state_ == "done") {
                note_ = "已清理; 重新扫描后上面的占用数字才会更新";
                rebuild();
            }
            emit changed();
            emit cleanChanged();
            emit toast(msg);
        });
    }).detach();
}

void StorageService::cancelClean() {
    if (cancelClean_)
        cancelClean_->store(true);
}

void StorageService::dismissResult() {
    if (cleanState_ != "done")
        return;
    cleanState_ = "idle";
    cleanResult_.clear();
    emit cleanChanged();
}

// HX_TOP_STORAGE_DEMO (headless screenshots, fixture HOME only): folded picks everything; groups also opens one
// category; clean then starts moving it all to the trash; confirm opens the confirm step
void StorageService::demoStep() {
    auto demo = qEnvironmentVariable("HX_TOP_STORAGE_DEMO");
    if (demo != "folded" && demo != "groups" && demo != "clean" && demo != "confirm")
        return;
    selectAll(true);
    // open the category that shows the most: one whose rule has several places
    if (demo != "folded") {
        const CategoryGroup *open = groups_.empty() ? nullptr : &groups_[0];
        for (const auto &g : groups_)
            if (std::any_of(g.rules.begin(), g.rules.end(), [](const RuleGroup &r) { return r.items.size() > 1; })) {
                open = &g;
                break;
            }
        if (open)
            toggleExpanded(q(categoryKey(open->category)));
    }
    if (demo == "clean")
        QTimer::singleShot(1500, this, [this] { clean(false); });
}

void StorageService::openFolder(const QString &path) const {
    QDesktopServices::openUrl(QUrl::fromLocalFile(path));
}
