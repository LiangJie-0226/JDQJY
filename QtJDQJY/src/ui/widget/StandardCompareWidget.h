#ifndef STANDARDCOMPAREWIDGET_H
#define STANDARDCOMPAREWIDGET_H

#include <QWidget>
#include <QString>
#include <QVector>

class QLabel;

/**
 * @brief 对照表单行数据结构。
 *
 * 包含指标名称、标准范围描述、实测值字符串、
 * 是否通过以及是否已判定的标志。
 */
struct CompareRow {
    QString name;        /**< 指标名称 */
    QString standard;    /**< 标准范围描述 */
    QString measured;    /**< 实测值字符串 */
    bool pass = false;   /**< 是否通过 */
    bool judged = false; /**< 是否已判定 */
};

/**
 * @file StandardCompareWidget.h
 * @brief 实测 vs 标准阈值对照：展示实测值与型号库标准阈值的对比。
 *
 * 每行显示一个指标（名称、标准、实测值、结果），
 * 结果通过/超标/未测分别用绿色/红色/灰色标识。
 */
class StandardCompareWidget : public QWidget
{
    Q_OBJECT
public:
    explicit StandardCompareWidget(QWidget *parent = nullptr);

    /**
     * @brief 更新指定行的数据。
     * @param index 行索引 0..5
     * @param row   新的 CompareRow 数据
     */
    void setRow(int index, const CompareRow &row);

    /** @brief 全部重置为默认未测状态（"--" / 未测）。 */
    void resetAll();

private:
    struct RowWidgets {
        QLabel *name     = nullptr; /**< 指标名称 */
        QLabel *standard = nullptr; /**< 标准范围 */
        QLabel *measured = nullptr; /**< 实测值 */
        QLabel *result   = nullptr; /**< 结果标识 */
    };

    QVector<RowWidgets> m_rows; /**< 6 行对照数据 */

    /** @brief 初始化 6 行预设指标。 */
    void initRows();

    /**
     * @brief 根据 CompareRow 更新界面显示。
     * @param rw 界面控件组
     * @param r  数据
     */
    void applyRow(RowWidgets &rw, const CompareRow &r);
};

#endif // STANDARDCOMPAREWIDGET_H
