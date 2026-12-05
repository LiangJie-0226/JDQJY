#ifndef METRICROUND_MODEL_H
#define METRICROUND_MODEL_H
#include <QAbstractListModel>
#include <QMap>
#include <QVariantMap>
#include <algorithm>

// Each row is one round; changing a round preserves other delegates and scroll state.
class MetricRoundModel final : public QAbstractListModel
{
public:
    explicit MetricRoundModel(QObject *parent = nullptr) : QAbstractListModel(parent) {}
    int rowCount(const QModelIndex &parent = {}) const override { return parent.isValid() ? 0 : m_rows.size(); }
    QVariant data(const QModelIndex &index, int role) const override {
        if (!index.isValid() || index.row() < 0 || index.row() >= m_rows.size())
            return {};
        const auto &row = m_rows.at(index.row());
        if (role == Qt::UserRole)
            return row;
        if (role == Qt::UserRole + 1)
            return row.value(QStringLiteral("label"));
        return {};
    }
    // 单独提供轮次名称，切轮列表无需复制每轮的测量记录。
    QHash<int, QByteArray> roleNames() const override {
        return {{Qt::UserRole, "roundEntry"}, {Qt::UserRole + 1, "label"}};
    }
    void updateRounds(const QMap<int, QVariantList> &cycles, bool reset) {
        if (reset) {
            beginResetModel();
            m_rows.clear();
            m_rows.reserve(cycles.size());
        }
        for (auto it = cycles.cbegin(); it != cycles.cend(); ++it) {
            const int cycle = it.key();
            const QVariantMap row{{"cycle", cycle}, {"label", tr("第%1轮").arg(cycle)}, {"records", it.value()}};
            // QMap 已按轮次排序，整表加载时顺序追加即可。
            if (reset) {
                m_rows.append(row);
                continue;
            }
            const auto existing = std::lower_bound(m_rows.cbegin(), m_rows.cend(), cycle,
                [](const QVariantMap &entry, int number) {
                    return entry.value(QStringLiteral("cycle")).toInt() < number;
                });
            const int position = int(existing - m_rows.cbegin());
            if (existing != m_rows.cend() && existing->value(QStringLiteral("cycle")).toInt() == cycle) {
                if (*existing != row) {
                    m_rows[position] = row;
                    emit dataChanged(index(position), index(position), {Qt::UserRole});
                }
            } else {
                beginInsertRows({}, position, position);
                m_rows.insert(position, row);
                endInsertRows();
            }
        }
        if (reset) endResetModel();
    }
private:
    QList<QVariantMap> m_rows;
};
#endif
