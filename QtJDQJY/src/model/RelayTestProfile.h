/**
 * @file RelayTestProfile.h
 * @brief 实验工作台使用的数据库配置快照。
 *
 * 该文件只定义业务数据，不包含数据库查询和协议序列化。一次任务开始前，
 * Qt会把型号、关联案例及指标阈值解析为一个不可歧义的配置快照，后续BACP
 * 服务只接收该快照，避免UI层直接处理协议字节。
 */
#ifndef RELAYTESTPROFILE_H
#define RELAYTESTPROFILE_H

#include <QList>
#include <QMap>
#include <QString>

/** @brief 数据库中可供工作台选择的测试案例摘要。 */
struct RelayTestCaseOption
{
    int id = -1;              ///< test_case.test_case_id
    QString name;             ///< 案例显示名称
    QString version;          ///< 案例版本
};

/** @brief 数据库中可供工作台选择的继电器型号摘要。 */
struct RelayModelOption
{
    int id = -1;              ///< relay_template.relay_template_id
    QString code;             ///< 型号业务编码
    QString modelName;        ///< 型号全称
    QString voltageText;      ///< 额定电压显示文本
    double ratedVoltage = 0;  ///< 额定电压，单位V
    QString coilText;         ///< 线圈阻抗范围显示文本
    int contactGroups = 0;    ///< 转换触点组数
    QList<RelayTestCaseOption> cases; ///< 该型号已关联且启用的测试案例
};

/** @brief 一个型号测试指标及其判定范围。 */
struct RelayMetricRule
{
    int linkId = -1;          ///< template_item_link.link_id
    int itemBit = -1;         ///< 指标位编号0~11
    QString name;             ///< 指标名称
    QString channel;          ///< NC、NO或空
    QString unit;             ///< 数据库计量单位
    QString description;      ///< template_item.description指标说明/备注
    bool hasMin = false;      ///< 是否存在下限
    bool hasMax = false;      ///< 是否存在上限
    double minValue = 0.0;    ///< 下限
    double maxValue = 0.0;    ///< 上限
    bool required = false;    ///< 是否为必测指标
};

/** @brief 测试案例中用于驱动执行状态机的规则。 */
struct RelayCaseRule
{
    enum class Mode : quint8 {
        StepUp = 1,           ///< 步进升压测试
        Rated = 2,            ///< 额定电压综合测试
        Aging = 3             ///< 老化测试
    };

    Mode mode = Mode::Rated;          ///< 执行模式，默认额定电压综合测试
    qint32 startVoltageMv = 0;        ///< 步进起始电压（mV）
    qint32 maxVoltageMv = 24000;      ///< 步进最高电压（mV）
    qint32 stepVoltageMv = 100;       ///< 步进电压增量（mV）
    qint32 ratedVoltageMv = 24000;    ///< 额定电压（mV）
    qint32 currentLimitUa = 0;        ///< 保护电流上限（uA）；0表示本轮不由软件配置限流
    quint32 stableTimeMs = 500;       ///< 每步稳定等待时间（ms）
    quint32 energizeTimeMs = 1000;    ///< 线圈通电时间（ms）
    quint32 deenergizeTimeMs = 500;   ///< 线圈断电时间（ms）
    quint32 actionTimeoutMs = 10000;  ///< 单动作超时时间（ms）；须覆盖电源大步距跳变的到压收敛时间
    quint16 cycleCount = 1;           ///< 老化循环次数
    quint32 cycleDelayMs = 500;       ///< 老化相邻两轮之间的延迟时间（ms）
    quint16 metricMask = 0xFFFFU; ///< 当前案例参与计算和判定的型号指标位图
};

/** @brief XML Workflow中一个通过白名单校验的可执行步骤。 */
struct RelayWorkflowStep
{
    int order = 0;                         ///< 全流程连续步骤号
    QString code;                          ///< 标准动作代码，不是自由脚本
    QString owner;                         ///< Qt、MCU或Qt+MCU
    int state = -1;                        ///< 开关状态；非开关动作保持-1
    bool inCycle = false;                  ///< 是否位于老化Cycle循环体内
    QString action;                        ///< 仅用于界面显示
    QMap<QString, QString> parameters;     ///< 已校验的固定参数引用或算法标识
};

/** @brief XML Workflow解析后的执行计划。 */
struct RelayWorkflow
{
    QString mode;                          ///< STEP_UP、RATED或AGING
    QList<RelayWorkflowStep> steps;        ///< 按order排序的完整步骤
    bool hasCycle = false;                 ///< 是否包含一个Cycle
    QString cycleCountSource;              ///< 当前只允许cycleCount
    int cycleFirstOrder = 0;               ///< 循环体第一个步骤号
    int cycleLastOrder = 0;                ///< 循环体最后一个步骤号
};

/** @brief 型号、案例、执行规则和判定指标合并后的任务配置快照。 */
struct RelayTestProfile
{
    int templateId = -1;              ///< 型号主键（relay_template_id）
    QString templateCode;             ///< 型号业务编码
    QString templateName;             ///< 型号全称
    int testCaseId = -1;              ///< 测试案例主键（test_case_id）
    QString testCaseName;             ///< 测试案例名称
    QString testCaseVersion;          ///< 测试案例版本
    QString dutSerial;                ///< 工位录入的真实DUT序列号（启动时写入子任务快照）
    int contactGroups = 0;            ///< 触点组数
    quint16 enabledMetricMask = 0;    ///< 启用指标位图
    quint16 requiredMetricMask = 0;   ///< 必测指标位图（须为启用位图的子集）
    RelayCaseRule caseRule;           ///< 案例执行规则
    RelayWorkflow workflow;           ///< XML 解析后的执行计划
    QList<RelayMetricRule> metrics;   ///< 参与判定的指标阈值列表

    /** @brief 判断快照是否具备启动测试所需的基本关联。 */
    bool isValid() const
    {
        return templateId > 0
            && testCaseId > 0
            && !templateCode.isEmpty()
            && !testCaseName.isEmpty()
            && contactGroups > 0
            && !workflow.steps.isEmpty()
            && !metrics.isEmpty()
            && enabledMetricMask != 0U
            && caseRule.metricMask == enabledMetricMask
            && (requiredMetricMask & ~enabledMetricMask) == 0U;
    }
};

#endif // RELAYTESTPROFILE_H
