#ifndef VOLTAGECHARTWIDGET_H
#define VOLTAGECHARTWIDGET_H

#include <QWidget>
#include <QVector>

/**
 * @file VoltageChartWidget.h
 * @brief 升压扫描步序号-电压散点图（自绘）。
 *
 * 用于直观展示继电器升压扫描过程中各步的设定电压、实际读取电压及触点状态，
 * 支持标记吸合/释放临界点。
 */

/**
 * @brief 扫描点数据结构
 */
struct ScanPoint {
    int stepIndex;       ///< 扫描步序号（X轴）
    double setVoltage;   ///< 设定输出电压（Y轴主值）
    double readVoltage;  ///< 实际读取电压（用于显示偏差）
    bool contactClosed;  ///< 触点是否已闭合
};

class VoltageChartWidget : public QWidget
{
    Q_OBJECT
public:
    explicit VoltageChartWidget(QWidget *parent = nullptr);

    /**
     * @brief 设置 Y 轴电压显示范围。
     * @param minV 最小电压（V）
     * @param maxV 最大电压（V）
     */
    void setRange(double minV, double maxV);

    /**
     * @brief 设置 X 轴最大步数（用于缩放）。
     * @param maxSteps 最大扫描步数
     */
    void setMaxSteps(int maxSteps);

    /**
     * @brief 追加一个扫描点。
     * @param stepIndex    扫描步序号
     * @param setVoltage   设定输出电压（V）
     * @param readVoltage  实际读取电压（V）
     * @param contactClosed 触点是否已闭合
     */
    void appendScanPoint(int stepIndex, double setVoltage,
                         double readVoltage, bool contactClosed);

    /**
     * @brief 兼容旧接口：追加电压采样点。
     * @param voltage 采样电压值（V）
     *
     * 内部映射为 appendScanPoint(m_points.size(), voltage, voltage, false)。
     */
    void appendSample(double voltage);

    /**
     * @brief 标记吸合临界点。
     * @param stepIndex 吸合步序号
     * @param voltage   吸合电压（V）
     */
    void setPickupMarker(int stepIndex, double voltage);

    /**
     * @brief 标记释放临界点。
     * @param stepIndex 释放步序号
     * @param voltage   释放电压（V）
     */
    void setReleaseMarker(int stepIndex, double voltage);

    /** @brief 清空所有扫描点、标记并重绘。 */
    void reset();

    /** @brief 获取最新设定电压，若为空则返回 0.0。 */
    double currentVoltage() const;

protected:
    void paintEvent(QPaintEvent *) override;

private:
    double m_minV = 0.0;           ///< Y 轴下限电压
    double m_maxV = 6.0;           ///< Y 轴上限电压
    int m_maxSteps = 500;          ///< X 轴最大步数（用于缩放）
    QVector<ScanPoint> m_points;   ///< 扫描点数据缓冲区

    bool m_hasPickup = false;      ///< 是否已设置吸合临界点
    int m_pickupStep = -1;         ///< 吸合临界点步序号
    double m_pickupVoltage = 0.0;  ///< 吸合临界点电压

    bool m_hasRelease = false;     ///< 是否已设置释放临界点
    int m_releaseStep = -1;        ///< 释放临界点步序号
    double m_releaseVoltage = 0.0; ///< 释放临界点电压
};

#endif // VOLTAGECHARTWIDGET_H
