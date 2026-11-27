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

#include "widget/ElidedLabel.h"

class QLabel;
class QComboBox;
class QGridLayout;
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

    /** @brief 在8工位紧凑卡片与单工位原型布局之间切换。 */
    void setExpanded(bool expanded);

    /**
     * @brief 写入扫码匹配后的继电器和方案信息。
     * @param model 继电器型号
     * @param voltage 额定线圈电压
     * @param coilResistance 线圈电阻显示文本
     * @param contactGroups 转换触点组数
     * @param sampleCode 样品编号
     * @param plans 当前型号允许使用的测试方案
     */
    void setRelay(const QString &model,
                  const QString &voltage,
                  const QString &coilResistance,
                  int contactGroups,
                  const QString &sampleCode,
                  const QStringList &plans);

    /** @brief 使用数据库型号目录刷新型号下拉框。 */
    void setRelayTypes(const QStringList &models);

    /**
     * @brief 设置型号和测试案例选择器是否允许用户操作。
     * @param enabled true允许选择；false锁定当前执行快照。
     */
    void setSelectionEnabled(bool enabled);

    /** @brief 原子更新卡片保存后的型号和案例选择。 */
    void setSelection(const QString &model, const QString &plan);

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

    /** @brief 更新当前工位真实DUT序列号。 */
    void setSampleCode(const QString &sampleCode) { m_sampleCode = sampleCode.trimmed(); }

    QString statusText() const;

signals:
    void presentationChanged();
    /** @brief 用户点击已识别卡片时发出。 */
    void selected(int slotIndex);

    /** @brief 用户在原型下拉框中修改继电器型号时发出。 */
    void relayTypeChanged(int slotIndex, const QString &model);

    /** @brief 用户修改该继电器关联测试方案时发出。 */
    void testPlanChanged(int slotIndex, const QString &plan);
    /** @brief 用户点击卡片底部配置区域，请求打开型号与案例弹框。 */
    void configurationRequested(int slotIndex);

protected:
    void mousePressEvent(QMouseEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    /** @brief 根据动态属性重新应用QSS。 */
    void refreshStyle();
    /** @brief 按隐藏选择器当前值刷新底部配置摘要。 */
    void refreshConfigurationText();

    int m_slotIndex = 0;              ///< 0基工位编号
    bool m_recognized = false;        ///< 是否已完成扫码匹配
    bool m_connected = false;         ///< 嵌入式板卡TCP连接+有心跳
    bool m_expanded = false;          ///< 是否使用单工位左右分栏布局
    QString m_sampleCode;             ///< 样品编号
    QString m_modelText;              ///< 当前型号原始文本
    QString m_voltageText;            ///< 当前额定电压原始文本
    int m_contactGroups = 4;          ///< 当前型号转换触点组数

    QFrame *m_headerFrame = nullptr;   ///< 紧凑卡片顶部工位号与状态
    ElidedLabel *m_stateLabel = nullptr;   ///< 卡片顶部状态
    QLabel *m_ledLabel = nullptr;     ///< 连接状态指示灯（绿=在线，灰=离线）
    ElidedLabel *m_modelLabel = nullptr;   ///< 继电器型号
    ElidedLabel *m_voltageLabel = nullptr; ///< 额定电压
    QLabel *m_singleMarkLabel = nullptr; ///< 单工位视图R序号标识
    QLabel *m_singleSubtitleLabel = nullptr; ///< 单工位视图当前工位说明
    ElidedLabel *m_singleStateLabel = nullptr; ///< 单工位视图右侧状态
    QLabel *m_sketchTitleLabel = nullptr; ///< 单工位视图“触点示意图”标题
    QLabel *m_profileModeLabel = nullptr;      ///< 快照测试模式
    ElidedLabel *m_profileParameterLabel = nullptr; ///< 快照电压和循环参数
    ElidedLabel *m_profileMetricLabel = nullptr;    ///< 快照指标摘要
    QLabel *m_placeholder = nullptr;  ///< 未识别占位内容
    QComboBox *m_typeCombo = nullptr; ///< 原型阶段的型号选择器
    QComboBox *m_planCombo = nullptr; ///< 测试方案选择器
    QFrame *m_configFrame = nullptr; ///< 可点击的型号与案例配置区域
    ElidedLabel *m_configModelLabel = nullptr; ///< 配置区域型号值
    ElidedLabel *m_configCaseLabel = nullptr; ///< 配置区域案例值
    QPushButton *m_configButton = nullptr; ///< 型号与案例配置入口
    QPushButton *m_progressButton = nullptr; ///< 单工位任务详情入口
    QGridLayout *m_recognizedLayout = nullptr; ///< 可在紧凑/展开模式间重排的主体布局
    QFrame *m_modelBar = nullptr;      ///< 型号标题行
    QFrame *m_diagramFrame = nullptr;  ///< 触点示意图容器
    QFrame *m_profileFrame = nullptr;  ///< 案例和指标摘要
    QStackedWidget *m_bodyStack = nullptr; ///< 已识别/未识别内容切换
    RelayContactSketch *m_sketch = nullptr; ///< 紧凑继电器示意图
};

#endif // RELAYWORKSTATIONCARD_H
