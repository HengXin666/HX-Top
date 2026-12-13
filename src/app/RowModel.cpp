#include "RowModel.h"

static constexpr int kRowRole = Qt::UserRole + 1;

QVariant RowModel::data(const QModelIndex &index, int role) const {
    if (!index.isValid() || index.row() >= rows_.size())
        return {};
    if (role == kRowRole)
        return rows_[index.row()];
    return {};
}

QHash<int, QByteArray> RowModel::roleNames() const { return {{kRowRole, "row"}}; }

void RowModel::setRows(QVariantList rows) {
    bool sameKeys = rows.size() == rows_.size();
    for (qsizetype i = 0; sameKeys && i < rows.size(); ++i)
        sameKeys = rows[i].toMap().value("key") == rows_[i].toMap().value("key");
    if (!sameKeys) {
        // remove rows from the end and append, so a stable prefix keeps its delegates
        qsizetype prefix = 0;
        while (prefix < rows.size() && prefix < rows_.size() &&
               rows[prefix].toMap().value("key") == rows_[prefix].toMap().value("key"))
            ++prefix;
        if (prefix < rows_.size()) {
            beginRemoveRows({}, int(prefix), int(rows_.size() - 1));
            rows_.resize(prefix);
            endRemoveRows();
        }
        for (qsizetype i = 0; i < prefix; ++i)
            if (rows_[i] != rows[i]) {
                rows_[i] = rows[i];
                emit dataChanged(index(int(i)), index(int(i)));
            }
        if (prefix < rows.size()) {
            beginInsertRows({}, int(prefix), int(rows.size() - 1));
            for (qsizetype i = prefix; i < rows.size(); ++i)
                rows_.push_back(rows[i]);
            endInsertRows();
        }
        emit countChanged();
        return;
    }
    for (qsizetype i = 0; i < rows.size(); ++i)
        if (rows_[i] != rows[i]) {
            rows_[i] = rows[i];
            emit dataChanged(index(int(i)), index(int(i)));
        }
}
