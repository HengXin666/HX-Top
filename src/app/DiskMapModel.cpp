#include "DiskMapModel.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QPointer>
#include <QProcess>
#include <QStandardPaths>
#include <thread>

namespace hx::disk_map {

static QString q(const std::string &s) {
    return QString::fromStdString(s);
}
static QString idOf(const Node *n) {
    return QString::number(reinterpret_cast<quintptr>(n), 16);
}

DiskMapModel::DiskMapModel(QObject *parent) : QObject(parent) {
    m_tick.setInterval(250);
    connect(&m_tick, &QTimer::timeout, this, &DiskMapModel::progressChanged);
}

DiskMapModel::~DiskMapModel() {
    if (m_progress)
        m_progress->cancel = true; // the worker owns its own copy of the shared state
}

QString DiskMapModel::progressText() const {
    if (!m_progress)
        return {};
    return QStringLiteral("%1 个文件 · %2 个目录 · %3")
        .arg(m_progress->files.load())
        .arg(m_progress->dirs.load())
        .arg(q(formatBytes(m_progress->bytes.load())));
}

void DiskMapModel::setMaxDepth(int d) {
    d = std::clamp(d, 2, 8);
    if (d == m_maxDepth)
        return;
    m_maxDepth = d;
    rebuildView();
}

void DiskMapModel::scan(const QString &root) {
    if (m_scanning)
        cancel();
    if (!root.isEmpty())
        m_rootPath = QFileInfo(root).absoluteFilePath();
    m_progress = std::make_shared<Progress>();
    m_scanning = true;
    m_tick.start();
    emit stateChanged();
    QPointer<DiskMapModel> self(this);
    auto pr = m_progress;
    ScanOptions opt;
    opt.root = m_rootPath.toStdString();
    std::thread([self, pr, opt] {
        QElapsedTimer t;
        t.start();
        auto tree = hx::disk_map::scan(opt, *pr);
        const bool cancelled = pr->cancel.load();
        const qint64 ms = t.elapsed();
        auto *raw = tree.release();
        QMetaObject::invokeMethod(
            QCoreApplication::instance(),
            [self, pr, raw, cancelled, ms] {
                std::unique_ptr<Node> owned(raw);
                if (self && self->m_progress == pr)
                    self->scanDone(std::move(owned), cancelled, ms);
            },
            Qt::QueuedConnection);
    }).detach();
}

void DiskMapModel::cancel() {
    if (m_progress)
        m_progress->cancel = true;
}

void DiskMapModel::scanDone(std::unique_ptr<Node> tree, bool cancelled, qint64 ms) {
    m_tick.stop();
    m_scanning = false;
    if (cancelled) {
        // A cancelled scan frees its partial tree; the previous result stays.
        emit stateChanged();
        emit progressChanged();
        return;
    }
    m_tree = std::move(tree);
    m_current = m_tree.get();
    // Skip levels that hold nothing but one directory (/home -> /home/hx); the breadcrumbs still go back.
    while (m_current && m_current->children.size() >= 1 && m_current->children.front()->dir &&
           m_current->children.front()->size * 100 >= m_current->size * 95)
        m_current = m_current->children.front().get();
    if (m_tree)
        m_summary = QStringLiteral("%1 · %2 个文件 · %3 个目录读不了 · 用时 %4 s")
                        .arg(q(formatBytes(m_tree->size)))
                        .arg(m_tree->files)
                        .arg(m_progress->errors.load())
                        .arg(ms / 1000.0, 0, 'f', 1);
    else
        m_summary = QStringLiteral("读不了 %1").arg(m_rootPath);
    emit stateChanged();
    emit progressChanged();
    emit treeChanged();
    rebuildView();
}

void DiskMapModel::clear() {
    cancel();
    m_tree.reset();
    m_current = nullptr;
    m_summary.clear();
    emit treeChanged();
    rebuildView();
}

QString DiskMapModel::currentPath() const {
    return m_current ? q(m_current->path()) : QString();
}
QString DiskMapModel::currentName() const {
    if (!m_current)
        return {};
    return m_current->parent ? q(m_current->name) : q(m_current->name);
}
QString DiskMapModel::currentSizeText() const {
    return m_current ? q(formatBytes(m_current->size)) : QString();
}
QString DiskMapModel::currentFilesText() const {
    return m_current ? QStringLiteral("%1 个文件").arg(m_current->files) : QString();
}

QVariantMap DiskMapModel::nodeMap(const Node *n, uint64_t size, int count) const {
    QVariantMap m;
    const uint64_t parentSize = m_current ? m_current->size : 0;
    m["size"] = double(size);
    m["sizeText"] = q(formatBytes(size));
    m["share"] = parentSize ? double(size) / double(parentSize) : 0.0;
    if (n) {
        const QString id = idOf(n);
        m_ids.insert(id, n);
        m["id"] = id;
        m["name"] = q(n->name);
        m["path"] = q(n->path());
        m["dir"] = n->dir;
        m["files"] = double(n->files);
        m["other"] = false;
    } else {
        m["id"] = QString();
        m["name"] = QStringLiteral("其他");
        m["path"] = QStringLiteral("%1 个小项").arg(count);
        m["dir"] = false;
        m["other"] = true;
        m["count"] = count;
    }
    return m;
}

void DiskMapModel::rebuildView() {
    m_ids.clear();
    m_segments.clear();
    m_crumbs.clear();
    m_ranked.clear();
    if (m_current) {
        for (const auto &s : sunburst(*m_current, m_maxDepth)) {
            QVariantMap m = nodeMap(s.node, s.size, s.count);
            m["depth"] = s.depth;
            m["start"] = s.start;
            m["span"] = s.span;
            m["top"] = s.top;
            m_segments << m;
        }
        std::vector<const Node *> chain;
        for (const Node *n = m_current; n; n = n->parent)
            chain.push_back(n);
        for (auto it = chain.rbegin(); it != chain.rend(); ++it)
            m_crumbs << QVariantMap{{"name", q((*it)->name)}, {"id", idOf(*it)}};
        for (const Node *n : chain)
            m_ids.insert(idOf(n), n);
        int i = 0;
        for (const auto &c : m_current->children) {
            if (i++ >= 60)
                break;
            m_ranked << nodeMap(c.get(), c->size, 0);
        }
        if (m_current->smallBytes)
            m_ranked << nodeMap(nullptr, m_current->smallBytes, int(m_current->smallCount));
    }
    emit viewChanged();
}

bool DiskMapModel::drill(const QString &id) {
    const Node *n = m_ids.value(id);
    if (!n || !n->dir || n == m_current)
        return false;
    m_current = n;
    rebuildView();
    return true;
}

void DiskMapModel::up() {
    if (m_current && m_current->parent) {
        m_current = m_current->parent;
        rebuildView();
    }
}

void DiskMapModel::crumb(int index) {
    const auto v = m_crumbs.value(index).toMap();
    if (const Node *n = m_ids.value(v.value("id").toString()); n && n != m_current) {
        m_current = n;
        rebuildView();
    }
}

QVariantList DiskMapModel::tiles(double w, double h) const {
    QVariantList out;
    if (!m_current)
        return out;
    for (const auto &t : treemap(*m_current, w, h)) {
        QVariantMap m = nodeMap(t.node, t.size, t.node ? 0 : int(m_current->smallCount));
        m["x"] = t.x;
        m["y"] = t.y;
        m["w"] = t.w;
        m["h"] = t.h;
        m["index"] = t.index;
        out << m;
    }
    return out;
}

void DiskMapModel::openInFileManager(const QString &path) const {
    if (path.isEmpty() || !path.startsWith(QLatin1Char('/')))
        return;
    const QString dolphin = QStandardPaths::findExecutable("dolphin");
    if (!dolphin.isEmpty()) {
        QFileInfo fi(path);
        if (fi.isDir())
            QProcess::startDetached(dolphin, {path});
        else
            QProcess::startDetached(dolphin, {"--select", path});
        return;
    }
    const QFileInfo fi(path);
    QProcess::startDetached("xdg-open", {fi.isDir() ? path : fi.absolutePath()});
}

} // namespace hx::disk_map
