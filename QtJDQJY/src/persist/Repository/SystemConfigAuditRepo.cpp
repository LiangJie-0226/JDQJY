/**
 * @file SystemConfigAuditRepo.cpp
 * @brief SystemConfigAuditRepo 实现：审计记录插入与关键 key 集合定义。
 *
 * 作者：LiangJie
 * 创建时间：2026-04-29
 * 修改时间：2026-04-29
 */
#include "SystemConfigAuditRepo.h"
#include "persist/Database.h"
#include <QSqlQuery>

/** @brief 插入一条审计记录；oldValue 为 QString()（null）时写入数据库 NULL。 */
bool SystemConfigAuditRepo::append(const QString &key,
                                   const QString &oldValue,
                                   const QString &newValue,
                                   const QString &changedBy)
{
    auto q = Database::instance()->prepare(
        "INSERT INTO system_config_audit (key, old_value, new_value, changed_by) "
        "VALUES (?, ?, ?, ?)");
    q.addBindValue(key);
    q.addBindValue(oldValue.isNull() ? QVariant() : QVariant(oldValue));
    q.addBindValue(newValue);
    q.addBindValue(changedBy);
    return q.exec();
}

const QSet<QString> &SystemConfigAuditRepo::criticalKeys()
{
    /*
     * TODO（LiangJie 决策 5–10 行）：按需增删
     *
     * 当前默认认为"会影响测试行为或安全"的几项需要审计：
     *   - device_port / device_baud   ：通信参数，错配会让设备失联
     *   - default_template            ：默认型号变更影响后续校验流程
     *   - data_retention_days         ：数据生命周期，合规相关
     *
     * 显示类（theme/language）、路径类（report_output_dir/testcase_template_dir）
     * 和单纯行为开关（auto_save）默认不进入审计。
     */
    static const QSet<QString> kKeys = {
        QStringLiteral("device_port"),
        QStringLiteral("device_baud"),
        QStringLiteral("default_template"),
        QStringLiteral("data_retention_days"),
    };
    return kKeys;
}
