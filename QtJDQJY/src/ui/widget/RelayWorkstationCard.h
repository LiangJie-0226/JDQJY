/**
 * @file RelayWorkstationCard.h
 * @brief 实验工作台中的单个继电器工位卡片。
 *
 * 卡片只负责界面展示和用户选择，不解析扫码数据或通信协议。业务层完成
 * 扫码匹配后，通过 setRelay() 将继电器型号、样品号和可用方案写入卡片。
 */
#ifndef RELAYWORKSTATIONCARD_H
#define RELAYWORKSTATIONCARD_H

#include <QFrame>
#include <QStringList>

class QLabel;
class QComboBox;
class QPushButton;
class QStackedWidget;
class RelayContactSketch;

class RelayWorkstationCard : public QFrame
{
    Q_OBJECT
public:
    /** @brief 卡片顶部的语义状态。 */
    enum class State {
        Idle,
        Checking,
        Validated,
        Running,
        Completed,
        Stopped,
        Failed
    };

    explicit RelayWorkstationCard(int slotIndex, QWidget *parent = nullptr);

    /** @brief 设置该工位是否已经识别到继电器。 */
    void setRecognized(bool recognized);

    /** @brief 返回该工位是否已经识别到继电器。 */
    bool isRecognized() const { return m_recognized; }

    /** @brief 设置卡片是否为当前选中的工位。 */
    void setSelected(bool selected);

    /**
     * @brief 写入扫码匹配后的继电器和方案信息。
     * @param model 继电器型号
     * @param voltage 额定线圈电压
     * @param coilResistance 线圈电阻显示文本
     * @param sampleCode 样品编号
     * @param plans 当前型号允许使用的测试方案
     */
    void setRelay(const QString &model,
                  const QString &voltage,
                  const QString &coilResistance,
                  const QString &sampleCode,
                  const QStringList &plans);

    /** @brief 使用数据库型号目录刷新型号下拉框。 */
    void setRelayTypes(const QStringList &models);

    /**
     * @brief 设置型号和测试案例选择器是否允许用户操作。
     * @param enabled true允许选择；false锁定当前执行快照。
     */
    void setSelectionEnabled(bool enabled);

    /** @brief 设置卡片顶部状态文字和颜色。 */
    void setState(State state, const QString &text);

    /**
     * @brief 展示当前型号与案例合并后的任务快照摘要。
     * @param modeText 测试模式，例如“额定电压综合”
     * @param parameterText 模式参数，例如“24.000V · 500轮”
     * @param metricText 已选指标摘要
     */
    void setProfileSummary(const QString &modeText,
                           const QString &parameterText,
                           const QString &metricText);

    /** @brief 设置继电器示意图的吸合状态。 */
    void setEnergized(bool energized);

    /** @brief 设置该工位嵌入式板卡的TCP连接状态，驱动头部指示灯变化。 */
    void setConnected(bool connected);

    /** @brief 返回当前工位是否在线（嵌入式板卡TCP已连接且有心跳）。 */
    bool isConnected() const { return m_connected; }

    /** @brief 返回当前卡片选中的测试方案。 */
    QString selectedPlan() const;
    /** @brief 在刷新目录后恢复仍然存在的案例选择。 */
    void setSelectedPlan(const QString &plan);

    /** @brief 返回当前卡片选择的继电器型号编码。 */
    QString selectedModel() const;

    /** @brief 返回样品编号。 */
    QString sampleCode() const { return m_sampleCode; }

    /** @brief 控制任务完成后的“查看报告”入口。 */
    void setReportAvailable(bool available);

signals:
    /** @brief 用户点击已识别卡片时发出。 */
    void selected(int slotIndex);

    /** @brief 用户在原型下拉框中修改继电器型号时发出。 */
    void relayTypeChanged(int slotIndex, const QString &model);

    /** @brief 用户修改该继电器关联测试方案时发出。 */
    void testPlanChanged(int slotIndex, const QString &plan);
    /** @brief 用户点击本工位的固定报告入口。 */
    void reportRequested(int slotIndex);

protected:
    void mousePressEvent(QMouseEvent *event) override;

private:
    /** @brief 根据动态属性重新应用QSS。 */
    void refreshStyle();

    int m_slotIndex = 0;              ///< 0基工位编号
    bool m_recognized = false;        ///< 是否已完成扫码匹配
    bool m_connected = false;         ///< 嵌入式板卡TCP连接+有心跳
    QString m_sampleCode;             ///< 样品编号

    QLabel *m_stateLabel = nullptr;   ///< 卡片顶部状态
    QLabel *m_ledLabel = nullptr;     ///< 连接状态指示灯（绿=在线，灰=离线）
    QLabel *m_modelLabel = nullptr;   ///< 继电器型号
    QLabel *m_voltageLabel = nullptr; ///< 额定电压
    QLabel *m_profileModeLabel = nullptr;      ///< 快照测试模式
    QLabel *m_profileParameterLabel = nullptr; ///< 快照电压和循环参数
    QLabel *m_profileMetricLabel = nullptr;    ///< 快照指标摘要
    QLabel *m_placeholder = nullptr;  ///< 未识别占位内容
    QComboBox *m_typeCombo = nullptr; ///< 原型阶段的型号选择器
    QComboBox *m_planCombo = nullptr; ///< 测试方案选择器
    QPushButton *m_reportButton = nullptr; ///< 完成后查看报告按钮
    QStackedWidget *m_bodyStack = nullptr; ///< 已识别/未识别内容切换
    RelayContactSketch *m_sketch = nullptr; ///< 紧凑继电器示意图
};

#endif // RELAYWORKSTATIONCARD_H
