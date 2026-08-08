#ifndef RELAYTESTPROFILESERVICE_H
#define RELAYTESTPROFILESERVICE_H

#include <QObject>

#include "model/RelayTestProfile.h"

/**
 * @file RelayTestProfileService.h
 * @brief 将数据库型号、关联案例和指标配置组装为工作台任务快照。
 */

/**
 * @class RelayTestProfileService
 * @brief 将数据库型号、关联案例和指标配置组装为工作台任务快照。
 *
 * 工作台启动任务前调用 resolve() 一次性完成：型号/案例状态校验、
 * 案例 XML（TCGL）解析、关联指标与型号指标配置的匹配校验，
 * 输出可直接下发执行的 RelayTestProfile。
 */
class RelayTestProfileService : public QObject
{
    Q_OBJECT
public:
    explicit RelayTestProfileService(QObject *parent = nullptr);

    /**
     * @brief 查询所有启用型号及其已关联的启用案例。
     * @param error 查询失败或配置不完整时的说明，可为空。
     * @return 型号选项列表（仅含有关联启用案例的型号）
     */
    QList<RelayModelOption> catalog(QString *error = nullptr) const;

    /**
     * @brief 解析指定型号和案例，生成启动任务所需的完整配置快照。
     * @param templateId 继电器型号 ID
     * @param testCaseId 测试案例 ID（必须已关联到该型号）
     * @param profile [out] 输出的任务配置快照
     * @param error [out] 失败原因说明，可为空
     * @return 配置合法返回true；失败时不会留下半完整快照。
     */
    bool resolve(int templateId,
                 int testCaseId,
                 RelayTestProfile *profile,
                 QString *error = nullptr) const;

private:
    /**
     * @brief 解析并校验案例XML中的规则和Workflow执行计划。
     * @param xml 案例 xml_content（TCGL 格式文本）
     * @param scope [out] Header.scope 型号编码
     * @param rule [out] 解析出的执行规则
     * @param workflow [out] 解析出的 Workflow 执行计划
     * @param error [out] 校验失败原因
     * @return 全部校验通过返回 true
     */
    static bool parseCaseDefinition(const QString &xml,
                                    QString *scope,
                                    RelayCaseRule *rule,
                                    RelayWorkflow *workflow,
                                    QString *error);
};

#endif // RELAYTESTPROFILESERVICE_H
