// A list model of QVariantMap rows keyed by their "key" field; setRows changes only what changed, so a ListView
// keeps its scroll position and delegates
#pragma once

#include <QAbstractListModel>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

class RowModel : public QAbstractListModel {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("rows come from a service")
    Q_PROPERTY(int count READ count NOTIFY countChanged)

public:
    using QAbstractListModel::QAbstractListModel;
    int rowCount(const QModelIndex &parent = {}) const override { return parent.isValid() ? 0 : int(rows_.size()); }
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    int count() const { return int(rows_.size()); }
    void setRows(QVariantList rows);
    Q_INVOKABLE QVariantMap get(int i) const { return i >= 0 && i < rows_.size() ? rows_[i].toMap() : QVariantMap{}; }

signals:
    void countChanged();

private:
    QVariantList rows_;
};
