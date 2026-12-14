// The Storage page's work: an on-demand scan of the home directory, its biggest folders, cleanup suggestions and
// the removal of what the user picked; leaving the page cancels a scan and frees the result
#pragma once

#include <QObject>
#include <QTimer>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>
#include <memory>

#include <QSet>
#include <atomic>

#include "core/storage/clean.h"
#include "core/storage/selection.h"

class StorageService : public QObject {
    Q_OBJECT
    QML_NAMED_ELEMENT(Storage)
    QML_SINGLETON
    // idle, scanning, done
    Q_PROPERTY(QString state READ state NOTIFY changed)
    Q_PROPERTY(QVariantMap progress READ progress NOTIFY changed)
    Q_PROPERTY(QString summary READ summary NOTIFY changed)
    Q_PROPERTY(QVariantList children READ children NOTIFY changed)
    Q_PROPERTY(QVariantList crumbs READ crumbs NOTIFY changed)
    Q_PROPERTY(QVariantList categories READ categories NOTIFY changed)
    Q_PROPERTY(bool suggesting READ suggesting NOTIFY changed)
    Q_PROPERTY(int selectedCount READ selectedCount NOTIFY changed)
    Q_PROPERTY(double selectedBytes READ selectedBytes NOTIFY changed)
    Q_PROPERTY(bool selectionPermanentOk READ selectionPermanentOk NOTIFY changed)
    // items that can be picked, and none / some / all of them picked
    Q_PROPERTY(int selectableCount READ selectableCount NOTIFY changed)
    // picked items that cannot go to the trash (the trash itself): moving to the trash skips them
    Q_PROPERTY(int pickedPermanentOnly READ pickedPermanentOnly NOTIFY changed)
    Q_PROPERTY(QString allState READ allState NOTIFY changed)
    // idle, cleaning, done (the result is shown until dismissed or a new scan)
    Q_PROPERTY(QString cleanState READ cleanState NOTIFY cleanChanged)
    Q_PROPERTY(QVariantMap cleanProgress READ cleanProgress NOTIFY cleanChanged)
    Q_PROPERTY(QVariantMap cleanResult READ cleanResult NOTIFY cleanChanged)
    Q_PROPERTY(QString note READ note NOTIFY changed)
    Q_PROPERTY(QString home READ home CONSTANT)

public:
    explicit StorageService(QObject *parent = nullptr);
    ~StorageService() override;
    QString state() const { return state_; }
    QVariantMap progress() const { return progress_; }
    QString summary() const { return summary_; }
    QVariantList children() const { return children_; }
    QVariantList crumbs() const { return crumbs_; }
    QVariantList categories() const { return categories_; }
    bool suggesting() const { return suggesting_; }
    int selectedCount() const { return int(selection_.count()); }
    double selectedBytes() const { return double(selection_.bytes(suggestions_)); }
    bool selectionPermanentOk() const { return selection_.permanentOk(suggestions_); }
    int selectableCount() const;
    int pickedPermanentOnly() const;
    QString allState() const;
    QString cleanState() const { return cleanState_; }
    QVariantMap cleanProgress() const { return cleanProgress_; }
    QVariantMap cleanResult() const { return cleanResult_; }
    QString note() const { return note_; }
    QString home() const;

    Q_INVOKABLE void scan();
    Q_INVOKABLE void cancel();
    // the page left: stop and free everything
    Q_INVOKABLE void release();
    Q_INVOKABLE void enter(int id);
    Q_INVOKABLE void up();
    Q_INVOKABLE void toggle(const QString &id);
    // a category opens or folds; groups start folded
    Q_INVOKABLE void toggleExpanded(const QString &category);
    // pick or drop a whole category, one rule inside a category, or everything
    Q_INVOKABLE void setCategory(const QString &category, bool on);
    Q_INVOKABLE void setRule(const QString &category, const QString &rule, bool on);
    Q_INVOKABLE void selectAll(bool on);
    Q_INVOKABLE QVariantList selectedItems() const;
    // removes the picked items on a worker thread, reporting progress; cancelClean stops before the next item
    Q_INVOKABLE void clean(bool permanent);
    Q_INVOKABLE void cancelClean();
    Q_INVOKABLE void dismissResult();
    Q_INVOKABLE void openFolder(const QString &path) const;

signals:
    void changed();
    void cleanChanged();
    void toast(const QString &text);

private:
    void poll();
    void finish();
    void listDir();
    void rebuild();
    QVariantMap itemMap(const hx::storage::Suggestion &s) const;
    void demoStep();

    QString state_ = "idle", summary_, note_;
    QVariantMap progress_;
    QVariantList children_, crumbs_;
    std::unique_ptr<hx::storage::Scan> scan_;
    std::shared_ptr<hx::storage::Tree> tree_;
    std::vector<hx::storage::Suggestion> suggestions_;
    std::vector<hx::storage::CategoryGroup> groups_;
    hx::storage::Selection selection_;
    QSet<QString> expanded_;
    QVariantList categories_;
    QString cleanState_ = "idle";
    QVariantMap cleanProgress_, cleanResult_;
    std::shared_ptr<std::atomic<bool>> cancelClean_;
    std::uint32_t dir_ = 0;
    bool suggesting_ = false;
    int generation_ = 0;
    QTimer timer_;
};
