#ifndef CONTACTSTATEWIDGET_H
#define CONTACTSTATEWIDGET_H

#include <QWidget>
#include <QVector>

class QLabel;
class QGridLayout;

/**
 * @file ContactStateWidget.h
 * @brief 触点状态矩阵：实时展示继电器每对 NC/NO 触点的闭合/断开状态。
 *
 * 以矩阵形式呈现，行对应触点组（PAIR-1 ~ PAIR-N），
 * 列对应 NC 状态与 NO 状态，每个状态用圆点标识颜色。
 */
class ContactStateWidget : public QWidget
{
    Q_OBJECT
public:
    explicit ContactStateWidget(QWidget *parent = nullptr);

    /**
     * @brief 设置触点组数（2~8），超出范围自动钳位。
     * @param count 触点组数
     *
     * 调用后会重建矩阵布局，所有状态重置为断开。
     */
    void setPairCount(int count);

    /**
     * @brief 设置单对触点的 NC/NO 闭合状态。
     * @param pair      触点组索引（0-based）
     * @param ncClosed  NC 是否闭合
     * @param noClosed  NO 是否闭合
     */
    void setContactState(int pair, bool ncClosed, bool noClosed);

    /** @brief 全部重置为断开状态。 */
    void resetAll();

private:
    struct StateDot {
        QLabel *nc = nullptr; /**< NC 状态圆点 */
        QLabel *no = nullptr; /**< NO 状态圆点 */
    };

    QGridLayout *m_grid = nullptr; /**< 矩阵布局 */
    QVector<StateDot> m_dots;      /**< 各组触点状态圆点 */
    int m_pairCount = 2;           /**< 当前触点组数 */

    /** @brief 按 m_pairCount 重建整个矩阵。 */
    void rebuildGrid();

    /**
     * @brief 创建单个状态圆点标签。
     * @param closed 是否闭合
     * @return 配置好的 QLabel 指针
     */
    QLabel *buildDot(bool closed);

    /**
     * @brief 更新单个圆点的显示状态。
     * @param label  目标标签
     * @param closed 是否闭合
     */
    void updateDot(QLabel *label, bool closed);
};

#endif // CONTACTSTATEWIDGET_H
