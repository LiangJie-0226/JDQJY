#ifndef METRICROUND_MODEL_H
#define METRICROUND_MODEL_H
#include <QAbstractListModel>
#include <QMap>
#include <QVariantMap>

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
        if (reset) { beginResetModel(); m_rows.clear(); }
        for (auto it = cycles.cbegin(); it != cycles.cend(); ++it) {
            const QVariantMap row{{"cycle", it.key()}, {"label", tr("第%1轮").arg(it.key())}, {"records", it.value()}};
            int position = 0;
            while (position < m_rows.size() && m_rows.at(position).value("cycle").toInt() < it.key()) ++position;
            if (position < m_rows.size() && m_rows.at(position).value("cycle").toInt() == it.key()) {
                if (m_rows.at(position) != row) { m_rows[position] = row; if (!reset) emit dataChanged(index(position), index(position), {Qt::UserRole}); }
            } else {
                if (!reset) beginInsertRows({}, position, position);
                m_rows.insert(position, row);
                if (!reset) endInsertRows();
            }
        }
        if (reset) endResetModel();
    }
private:
    QList<QVariantMap> m_rows;
};
#endif
