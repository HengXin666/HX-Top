// QML-facing space map. Scans only when asked; cancel() or a new scan drops the old tree.
#pragma once

#include "core/disk_map/disk_map.h"

#include <QHash>
#include <QObject>
#include <QTimer>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>
#include <memory>

namespace hx::disk_map {

// Registered in QML as DiskMapModel.
class DiskMapModel : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(bool scanning READ scanning NOTIFY stateChanged)
    Q_PROPERTY(bool hasData READ hasData NOTIFY treeChanged)
    Q_PROPERTY(QString root READ root NOTIFY stateChanged)
    Q_PROPERTY(QString progressText READ progressText NOTIFY progressChanged)
    Q_PROPERTY(QString summaryText READ summaryText NOTIFY treeChanged)
    Q_PROPERTY(QString currentPath READ currentPath NOTIFY viewChanged)
    Q_PROPERTY(QString currentName READ currentName NOTIFY viewChanged)
    Q_PROPERTY(QString currentSizeText READ currentSizeText NOTIFY viewChanged)
    Q_PROPERTY(QString currentFilesText READ currentFilesText NOTIFY viewChanged)
    Q_PROPERTY(QVariantList segments READ segments NOTIFY viewChanged)
    Q_PROPERTY(QVariantList breadcrumbs READ breadcrumbs NOTIFY viewChanged)
    Q_PROPERTY(QVariantList ranked READ ranked NOTIFY viewChanged)
    Q_PROPERTY(int maxDepth READ maxDepth WRITE setMaxDepth NOTIFY viewChanged)
public:
    explicit DiskMapModel(QObject *parent = nullptr);
    ~DiskMapModel() override;

    bool scanning() const { return m_scanning; }
    bool hasData() const { return bool(m_tree); }
    QString root() const { return m_rootPath; }
    QString progressText() const;
    QString summaryText() const { return m_summary; }
    QString currentPath() const;
    QString currentName() const;
    QString currentSizeText() const;
    QString currentFilesText() const;
    QVariantList segments() const { return m_segments; }
    QVariantList breadcrumbs() const { return m_crumbs; }
    QVariantList ranked() const { return m_ranked; }
    int maxDepth() const { return m_maxDepth; }
    void setMaxDepth(int d);

    Q_INVOKABLE void scan(const QString &root = QString());
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void clear();
    Q_INVOKABLE bool drill(const QString &id); // into a directory slice / row
    Q_INVOKABLE void up();
    Q_INVOKABLE void crumb(int index);
    Q_INVOKABLE QVariantList tiles(double w, double h) const;
    Q_INVOKABLE void openInFileManager(const QString &path) const; // Dolphin --select, else xdg-open
signals:
    void stateChanged();
    void progressChanged();
    void treeChanged();
    void viewChanged();

private:
    void rebuildView();
    void scanDone(std::unique_ptr<Node> tree, bool cancelled, qint64 ms);
    QVariantMap nodeMap(const Node *n, uint64_t size, int count) const;

    std::unique_ptr<Node> m_tree;
    const Node *m_current = nullptr;
    std::shared_ptr<Progress> m_progress;
    bool m_scanning = false;
    QString m_rootPath = QStringLiteral("/home");
    QString m_summary;
    int m_maxDepth = 5;
    QTimer m_tick;
    QVariantList m_segments, m_crumbs, m_ranked;
    mutable QHash<QString, const Node *> m_ids;
};

} // namespace hx::disk_map
