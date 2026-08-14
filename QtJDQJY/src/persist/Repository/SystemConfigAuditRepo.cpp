/**
 * @file SystemConfigAuditRepo.cpp
 * @brief system_config_audit 审计记录写入实现。
 *
 * Author : LiangJie
 * Created: 2026-08-08
 */
#include "SystemConfigAuditRepo.h"
#include "persist/Database.h"
#include "persist/DaoHelper.h"

#include <QSqlQuery>
#include <QVariant>

/**
 * @brief 关键配置 key 集合（决策 3B，仅在此集合内的 key 变更会写入审计表）。
 *
 * 设计：
 *   - 静态 const 引用返回，避免每次调用构造 QSet
 *   - 首次调用时构造一次，线程安全（局部 static magic statics）
 *   - 调整集合请同步修改 system_config 分类判断逻辑
 */
const QSet<QString> &SystemConfigAuditRepo::criticalKeys()
{
    static const QSet<QString> keys = {
        // —— 通信链路 ——
        QStringLiteral("device/host"),
        QStringLiteral("device/port"),
        QStringLiteral("device/protocol"),

        // —— 测试阈值 ——
        QStringLiteral("test/coilResistanceMin"),
        QStringLiteral("test/coilResistanceMax"),
        QStringLiteral("test/pickupVoltageMax"),
        QStringLiteral("test/dropoutVoltageMin"),
        QStringLiteral("test/contactResistanceMax"),
        QStringLiteral("test/operateTimeMax"),
        QStringLiteral("test/releaseTimeMax"),

        // —— 数据路径（涉及现场追溯） ——
        QStringLiteral("report/exportDir"),
        QStringLiteral("db/path"),
    };
    return keys;
}

/** @brief 插入一条审计记录；oldValue 为 null QString() 时写入数据库 NULL。 */
bool SystemConfigAuditRepo::append(const QString &key,
                                   const QString &oldValue,
                                   const QString &newValue,
                                   const QString &changedBy)
{
    // null QString → 空 QVariant → SQL NULL；非 null 保留原值。
    QVariantList binds {
        key,
        oldValue.isNull() ? QVariant() : QVariant(oldValue),
        newValue,
        changedBy
    };
    return DaoHelper::execInsert(Database::instance(),
        "INSERT INTO system_config_audit (key, old_value, new_value, changed_by)"
        " VALUES (?, ?, ?, ?)", binds) >= 0;
}
