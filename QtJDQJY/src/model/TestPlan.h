/**
 * @file TestPlan.h
 * @brief 测试任务参数集合头文件
 *
 * 由实验工作台根据数据库型号、关联案例和测试指标生成，随后作为工位执行快照使用。
 */
#ifndef TESTPLAN_H
#define TESTPLAN_H

#include <QString>

/**
 * @struct TestPlan
 * @brief 测试任务参数集合（轻量 POD 结构）
 *
 * 描述一次继电器测试任务的完整配置，包括被测器件信息、
 * 测试轮次、电压扫描范围及保护阈值等。
 */
struct TestPlan {
    QString calibTaskId;                         ///< 当前批次任务 UUID；首次执行时创建
    int     templateId    = -1;                  ///< 数据库继电器型号ID
    int     testCaseId    = -1;                  ///< 数据库测试案例ID
    QString modelName;                          ///< 数据库型号编码（仅展示，身份以templateId为准）
    QString lotNumber;                          ///< 生产批次号
    QString taskMode;                           ///< 数据库测试案例名称（仅展示，身份以testCaseId为准）

    int     rounds        = 3;                  ///< 重复测试轮数
    int     intervalMs    = 500;                ///< 轮间间隔，单位毫秒
    QString averageMode   = "多轮平均 + 离散度提醒"; ///< 数据处理方式

    double  startVoltage  = 0.00;               ///< 扫描起始电压（V）
    double  endVoltage    = 6.00;               ///< 扫描终止电压（V）
    double  stepVoltage   = 0.10;               ///< 每步电压增量（V）
    double  protectAmp    = 0.0;                ///< 过流保护阈值（A）；0表示不由软件配置
    QString sweepStrategy = "线性升压 + 临界点细扫"; ///< 电压扫描策略
    bool    autoIdentify  = true;               ///< 是否自动识别继电器型号

    /**
     * @brief 估算单轮升压总步数（含起点与终点）
     * @return 步数，若 stepVoltage <= 0 则返回 0
     */
    int totalSteps() const {
        if (stepVoltage <= 0) return 0;
        // 四舍五入取整后加 1，确保包含起点与终点
        return static_cast<int>((endVoltage - startVoltage) / stepVoltage + 0.5) + 1;
    }
};

#endif // TESTPLAN_H
