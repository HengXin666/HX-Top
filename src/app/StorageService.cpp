#include "StorageService.h"

#include <QDesktopServices>
#include <QUrl>
#include <thread>

#include "core/format.h"

namespace {
QString q(const std::string &s) { return QString::fromStdString(s); }
QString q(std::string_view s) { return QString::fromUtf8(s.data(), qsizetype(s.size())); }
QString bytes(std::uint64_t b) { return q(hx::format::bytes(b)); }
} // namespace

using namespace hx::storage;

StorageService::StorageService(QObject *parent) : QObject(parent) {
    timer_.setInterval(250);
    connect(&timer_, &QTimer::timeout, this, &StorageService::poll);
}

StorageService::~StorageService() { release(); }

QString StorageService::home() const { return q(hx::storage::home().value_or("")); }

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
    selected_.clear();
    children_.clear();
    crumbs_.clear();
    suggesting_ = false;
    state_ = "idle";
    progress_.clear();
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
        top.push_back(QVariantMap{{"name", q(p.top[i].first)},
                                  {"bytes", double(p.top[i].second)},
                                  {"frac", double(p.top[i].second) / max}});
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
    summary_ = QString("%1 · %2 个文件 · %3 秒").arg(bytes(s.bytes)).arg(s.files).arg(double(s.elapsedMs) / 1000.0, 0, 'f', 1);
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
            emit changed();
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
        crumbs_.push_back(QVariantMap{{"id", int(id)},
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

QVariantList StorageService::categories() const {
    QVariantList out;
    for (auto c : kCategories) {
        QVariantList items;
        std::uint64_t total = 0;
        for (const auto &s : suggestions_) {
            if (s.rule->category() != c)
                continue;
            total += s.bytes;
            QString path = q(s.path);
            if (auto h = home(); !h.isEmpty() && path.startsWith(h))
                path = "~" + path.mid(h.size());
            items.push_back(QVariantMap{{"id", q(s.id)},
                                        {"title", q(s.rule->title)},
                                        {"what", q(s.rule->what)},
                                        {"path", path},
                                        {"fullPath", q(s.path)},
                                        {"bytes", double(s.bytes)},
                                        {"risk", q(riskKey(s.rule->risk))},
                                        {"riskLabel", q(riskLabel(s.rule->risk))},
                                        {"back", s.rule->infoOnly ? "需要管理员"
                                                 : s.rule->regenerable ? "会自己回来"
                                                                       : "删了不会回来"},
                                        {"infoOnly", s.rule->infoOnly},
                                        {"note", s.note ? q(*s.note) : QString()},
                                        {"selected", selected_.contains(q(s.id))}});
        }
        if (!items.isEmpty())
            out.push_back(QVariantMap{{"key", q(categoryKey(c))},
                                      {"label", q(categoryLabel(c))},
                                      {"total", double(total)},
                                      {"items", items}});
    }
    return out;
}

double StorageService::selectedBytes() const {
    double t = 0;
    for (const auto &s : suggestions_)
        if (selected_.contains(q(s.id)))
            t += double(s.bytes);
    return t;
}

bool StorageService::selectionPermanentOk() const {
    for (const auto &s : suggestions_)
        if (selected_.contains(q(s.id)) && !s.rule->permanentOk)
            return false;
    return !selected_.isEmpty();
}

void StorageService::toggle(const QString &id) {
    for (const auto &s : suggestions_)
        if (q(s.id) == id && !s.rule->infoOnly) {
            if (!selected_.remove(id))
                selected_.insert(id);
            emit changed();
        }
}

QVariantList StorageService::selectedItems() const {
    QVariantList out;
    for (const auto &c : categories())
        for (const auto &i : c.toMap()["items"].toList())
            if (i.toMap()["selected"].toBool())
                out.push_back(i);
    return out;
}

void StorageService::clean(bool permanent) {
    auto env = Env::fromSystem();
    if (!env) {
        emit toast("读不到主目录, 没动");
        return;
    }
    std::vector<Suggestion> picked;
    for (const auto &s : suggestions_)
        if (selected_.contains(q(s.id)))
            picked.push_back(s);
    auto mode = permanent ? Mode::Permanent : Mode::Trash;
    std::thread([this, picked, mode, env = *env] {
        auto r = hx::storage::clean(picked, mode, env);
        QMetaObject::invokeMethod(this, [this, r, mode] {
            QString msg = QString("%1 %2 项, 共 %3")
                              .arg(mode == Mode::Trash ? "移到回收站" : "永久删除")
                              .arg(r.removed.size())
                              .arg(bytes(r.freed()));
            auto skipped = r.refused.size() + r.failed.size();
            if (skipped) {
                const auto &first = r.refused.empty() ? r.failed[0] : r.refused[0];
                msg += QString("; %1 项没动 (%2: %3)").arg(skipped).arg(q(first.first), q(first.second));
            }
            for (const auto &rm : r.removed)
                std::erase_if(suggestions_, [&](const Suggestion &s) { return s.path == rm.path; });
            selected_.clear();
            note_ = "已清理; 重新扫描后数字才会更新";
            emit changed();
            emit toast(msg);
        });
    }).detach();
}

void StorageService::openFolder(const QString &path) const { QDesktopServices::openUrl(QUrl::fromLocalFile(path)); }
