/**
 * @file SystemConfigAuditRepo.h
 * @brief system_config_audit 表数据访问对象（决策 3B 关键 key 变更审计）。
 *
 * Author : LiangJie
 * Created: 2026-04-29
 * Updated: 2026-04-29
 */
#ifndef SYSTEMCONFIGAUDITREPO_H
#define SYSTEMCONFIGAUDITREPO_H

#include <QSet>
#include <QString>

/**
 * @brief system_config_audit 表数据访问对象。
 *
 * 提供关键配置项变更的审计记录写入接口；
 * 审计范围由 criticalKeys() 决定，仅影响显示或路径的 key 默认不审计。
 */
class SystemConfigAuditRepo
{
public:
    /**
     * @brief 写一条审计记录（仅在 key 属于 criticalKeys 且 oldValue != newValue 时调用）。
     * @param key       配置键名。
     * @param oldValue  旧值。
     * @param newValue  新值。
     * @param changedBy 变更人（操作员用户名）。
     * @return 写入成功返回 true。
     */
    static bool append(const QString &key,
                       const QString &oldValue,
                       const QString &newValue,
                       const QString &changedBy);

    /**
     * @brief 关键 key 集合（决策 3B）。变更时写入 system_config_audit。
     *
     * TODO（LiangJie 决策 5–10 行）：
     *   下面的列表是默认建议；请按你们的合规/运维场景调整。
     *   判断标准：
     *     - 改了它会影响测试结果或现场安全 → 应审计
     *     - 仅影响显示 / 文件路径               → 通常不审计
     */
    static const QSet<QString> &criticalKeys();
};

#endif // SYSTEMCONFIGAUDITREPO_H
