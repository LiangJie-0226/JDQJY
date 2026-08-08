#ifndef RELAYTESTPROFILESERVICE_H
#define RELAYTESTPROFILESERVICE_H

#include <QObject>

#include "model/RelayTestProfile.h"

/**
 * @file RelayTestProfileService.h
 * @brief 将数据库型号、关联案例和指标配置组装为工作台任务快照。
 */
class RelayTestProfileService : public QObject
{
    Q_OBJECT
public:
    explicit RelayTestProfileService(QObject *parent = nullptr);

    /**
     * @brief 查询所有启用型号及其已关联的启用案例。
     * @param error 查询失败或配置不完整时的说明，可为空。
     */
    QList<RelayModelOption> catalog(QString *error = nullptr) const;

    /**
     * @brief 解析指定型号和案例，生成启动任务所需的完整配置快照。
     * @return 配置合法返回true；失败时不会留下半完整快照。
     */
    bool resolve(int templateId,
                 int testCaseId,
                 RelayTestProfile *profile,
                 QString *error = nullptr) const;

private:
    /** @brief 解析并校验案例XML中的规则和Workflow执行计划。 */
    static bool parseCaseDefinition(const QString &xml,
                                    QString *scope,
                                    RelayCaseRule *rule,
                                    RelayWorkflow *workflow,
                                    QString *error);
};

#endif // RELAYTESTPROFILESERVICE_H
