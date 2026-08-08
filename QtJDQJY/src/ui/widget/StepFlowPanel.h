#ifndef STEPFLOWPANEL_H
#define STEPFLOWPANEL_H

#include <QWidget>
#include <QFrame>
#include <QLabel>
#include <QVector>

/**
 * @file StepFlowPanel.h
 * @brief 实验工作台左栏：8步测试流程节点和6个关键指标卡。
 *
 * 流程节点编号 0..7 依次对应：
 *   0 读取任务配置 / 1 校验任务参数 / 2 安全状态确认 / 3 采集系统准备 /
 *   4 初始触点检查 / 5 步进升压采集 / 6 吸合与保持判定 / 7 汇总与安全收尾
 * 指标卡编号 0..5 依次对应：
 *   0 当前电压 / 1 线圈电流 / 2 触点状态 / 3 吸合电压 / 4 吸合时间 / 5 任务判定
 *
 * 状态字符串：
 *   "todo"   待执行 — 蓝色 BadgeInfo
 *   "active" 进行中 — 黄色 BadgeWarn + 高亮边框
 *   "done"   完成   — 绿色 BadgeOk
 */
class StepFlowPanel : public QWidget
{
    Q_OBJECT
public:
    explicit StepFlowPanel(QWidget *parent = nullptr);

    /**
     * @brief 更新指定流程节点的状态。
     * @param index  节点索引 0..7
     * @param status 状态字符串："todo"/"active"/"done"
     */
    void updateStep(int index, const QString &status);

    /**
     * @brief 更新指定指标卡的数值与颜色。
     * @param index         指标卡索引0..5，顺序与类说明保持一致
     * @param valueText     显示文本
     * @param colorObjName  QSS objectName，如 "ValueCyan"/"ValueLime"/"ValueAmber"/"ValueRed"
     */
    void setMetric(int index, const QString &valueText, const QString &colorObjName);

    /** @brief 重置所有步骤为 "todo"、所有指标卡为 "--"。 */
    void resetAll();

private:
    struct StepRow {
        QFrame *frame = nullptr; /**< 整行外框 */
        QLabel *idx   = nullptr; /**< 左侧序号圆标 */
        QLabel *title = nullptr; /**< 步骤标题 */
        QLabel *desc  = nullptr; /**< 步骤描述 */
        QLabel *badge = nullptr; /**< 右侧状态徽章 */
    };
    struct Metric {
        QLabel *k = nullptr; /**< 指标名称标签 */
        QLabel *v = nullptr; /**< 指标数值标签 */
    };

    QVector<StepRow> m_steps;   /**< 8 个流程节点 */
    QVector<Metric> m_metrics;  /**< 6 个指标卡 */

    /**
     * @brief 工厂方法：创建单个流程节点行。
     * @param n          序号（1-based，显示在圆标中）
     * @param title      步骤标题
     * @param desc       步骤描述
     * @param badge      徽章初始文本
     * @param badgeName  徽章 QSS objectName
     * @return 组装好的 StepRow
     */
    StepRow buildStep(int n, const QString &title, const QString &desc, const QString &badge, const QString &badgeName);

    /**
     * @brief 工厂方法：创建单个指标卡。
     * @param k             指标名称
     * @param v             初始数值文本
     * @param valueObjName  数值标签的 QSS objectName
     * @return 组装好的 Metric
     */
    Metric  buildMetric(const QString &k, const QString &v, const QString &valueObjName);
};

#endif // STEPFLOWPANEL_H
