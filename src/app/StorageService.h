// The Storage page's work: an on-demand scan of the home directory, its biggest folders, cleanup suggestions and
// the removal of what the user picked; leaving the page cancels a scan and frees the result
#pragma once

#include <QObject>
#include <QTimer>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>
#include <memory>

#include "core/storage/clean.h"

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
    QVariantList categories() const;
    bool suggesting() const { return suggesting_; }
    int selectedCount() const { return int(selected_.size()); }
    double selectedBytes() const;
    bool selectionPermanentOk() const;
    QString note() const { return note_; }
    QString home() const;

    Q_INVOKABLE void scan();
    Q_INVOKABLE void cancel();
    // the page left: stop and free everything
    Q_INVOKABLE void release();
    Q_INVOKABLE void enter(int id);
    Q_INVOKABLE void up();
    Q_INVOKABLE void toggle(const QString &id);
    Q_INVOKABLE QVariantList selectedItems() const;
    Q_INVOKABLE void clean(bool permanent);
    Q_INVOKABLE void openFolder(const QString &path) const;

signals:
    void changed();
    void toast(const QString &text);

private:
    void poll();
    void finish();
    void listDir();

    QString state_ = "idle", summary_, note_;
    QVariantMap progress_;
    QVariantList children_, crumbs_;
    std::unique_ptr<hx::storage::Scan> scan_;
    std::shared_ptr<hx::storage::Tree> tree_;
    std::vector<hx::storage::Suggestion> suggestions_;
    QSet<QString> selected_;
    std::uint32_t dir_ = 0;
    bool suggesting_ = false;
    int generation_ = 0;
    QTimer timer_;
};
