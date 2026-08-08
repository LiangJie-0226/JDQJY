#ifndef RELAYDIAGRAMWIDGET_H
#define RELAYDIAGRAMWIDGET_H

#include <QWidget>
#include <QTimer>

/**
 * @file RelayDiagramWidget.h
 * @brief 4PDT 继电器物理结构示意图（自绘 + 动效）。
 *
 * 画面要素：
 *   - 透明外壳 + 底部端子排
 *   - 左侧线圈绕组（橙色）+ 铁芯
 *   - 中部磁轭与衔铁连杆（setEnergized(true) 时整体倾斜以表现吸合）
 *   - 右侧 NC/COM/NO 三色接线柱 × N 对（setPairCount 控制对数）
 *   - 触点对周围有呼吸式 halo，提示"自动识别正在扫描"
 *
 * 全部用 QPainter 绘制，无外部 SVG 依赖。
 */
class RelayDiagramWidget : public QWidget
{
    Q_OBJECT
public:
    explicit RelayDiagramWidget(QWidget *parent = nullptr);

    /**
     * @brief 设置右侧触点对的显示数量。
     * @param n 对数，范围 1..4，超出范围会被自动钳制
     */
    void setPairCount(int n);          // 1..4

    /**
     * @brief 设置线圈 energized 状态，控制衔铁倾斜与触点切换。
     * @param on true 表示通电吸合，false 表示断电释放
     */
    void setEnergized(bool on);

protected:
    void paintEvent(QPaintEvent *) override;

private:
    int m_pairs = 4;          /**< 当前显示的触点对数量（1~4） */
    bool m_energized = false; /**< 线圈通电状态，影响衔铁角度与触点连接目标 */
    QTimer m_anim;            /**< 呼吸动画定时器，驱动 halo 脉动 */
    qreal m_phase = 0.0;      /**< 动画相位角（弧度），每帧递增 */
};

#endif // RELAYDIAGRAMWIDGET_H
