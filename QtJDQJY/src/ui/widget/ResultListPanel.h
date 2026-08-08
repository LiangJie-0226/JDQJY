#ifndef RESULTLISTPANEL_H
#define RESULTLISTPANEL_H

#include <QWidget>
#include <QLabel>
#include <QHash>
#include <QVector>

class QFrame;

/**
 * @file ResultListPanel.h
 * @brief 主视图右栏：实时计算结果 + 型号库标准 + 趋势 sparkline。
 *
 * 三段式布局：
 *   ① 计算结果列表 — 1 个 GLOBAL（吸合/释放/线圈）+ 4 个 PAIR-N（触点电压/电阻/动作）
 *      通过 setResult(group, desc, value, color) 增量更新；color 决定 PASS/WARN/FAIL 的色相。
 *   ② 型号库标准列表 — 当前硬编码示例值，下个迭代由 RelayTemplate 动态填充。
 *   ③ 趋势 sparkline — 双曲线（吸合电压 + 动作时间），最近 N 次轮均值。
 */
class ResultListPanel : public QWidget
{
    Q_OBJECT
public:
    explicit ResultListPanel(QWidget *parent = nullptr);

    /**
     * @brief 更新或设置某一结果行的数值与颜色。
     * @param group     分组名，如 "GLOBAL" 或 "PAIR-1"
     * @param desc      描述字段，如 "吸合电压"
     * @param valueText 要显示的数值文本
     * @param color     颜色标识："lime"/"amber"/"red"/"dim"，默认 "lime"
     *
     * key 由 group + "/" + desc 组合而成，用于在 m_rowIndex 中定位行索引。
     */
    void setResult(const QString &group, const QString &desc, const QString &valueText, const QString &color = "lime");

    /** @brief 重置所有结果行为默认 "--" 并恢复暗淡色。 */
    void resetResults();

    /**
     * @brief 预留接口：动态设置型号库标准（当前未实现）。
     * @param name  标准项名称
     * @param desc  标准描述
     * @param range 标准范围文本
     */
    void setStandard(const QString &name, const QString &desc, const QString &range);

    /**
     * @brief 向趋势图追加一对数据点。
     * @param pickupV 吸合电压
     * @param actMs   动作时间（毫秒）
     */
    void appendTrend(double pickupV, double actMs);

    /** @brief 清空趋势图数据。 */
    void resetTrend();

private:
    struct Row { QFrame *frame; QLabel *name; QLabel *desc; QLabel *value; };
    QVector<Row> m_rows;         /**< 结果行数组，按构造顺序存储 */
    QHash<QString, int> m_rowIndex; /**< group/desc → m_rows 索引的快速查找表 */

    QWidget *m_resultsWrap = nullptr; /**< 计算结果列表的容器 QWidget */
    QWidget *m_stdWrap = nullptr;     /**< 型号库标准列表的容器 QWidget */
    class SparkWidget *m_spark = nullptr; /**< 趋势 sparkline 自绘控件 */

    /**
     * @brief 工厂方法：创建单个结果行。
     * @param name      左侧分组名标签文本
     * @param desc      中间描述标签文本
     * @param valueText 右侧数值标签初始文本
     * @param color     数值颜色标识
     * @return 组装好的 Row 结构体
     */
    Row makeRow(const QString &name, const QString &desc, const QString &valueText, const QString &color);

    /**
     * @brief 向型号库标准区域追加一行标准。
     * @param name  标准项名称
     * @param desc  标准描述
     * @param range 标准范围
     */
    void addStandardRow(const QString &name, const QString &desc, const QString &range);
};

#endif // RESULTLISTPANEL_H
