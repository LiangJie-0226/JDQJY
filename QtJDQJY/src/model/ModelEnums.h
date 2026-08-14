/**
 * @file ModelEnums.h
 * @brief Qt 上位机业务模型共享枚举及数据库文本转换函数。
 *
 * 数据库仍保存稳定的英文文本或整数，业务代码使用强类型枚举，避免散落的
 * "PASS"、"ACTIVE"、"NC" 等魔法字符串。所有转换集中在本文件，确保
 * model、persist、service 三层使用同一套规则。
 */
#ifndef MODELENUMS_H
#define MODELENUMS_H

#include <QString>
#include <QtGlobal>

/** @brief 数据库记录启用状态。 */
enum class RecordStatus : quint8
{
    Inactive = 0,
    Active = 1
};

/** @brief 测试任务或测量结果状态。 */
enum class TestOutcome : quint8
{
    Pending = 0,
    Pass,
    Fail
};

/** @brief 继电器触点指标所属通道。 */
enum class ContactChannel : quint8
{
    None = 0,
    Nc,
    No
};

/** @brief 用户权限角色。 */
enum class UserRole : quint8
{
    Operator = 0,
    Administrator
};

inline QString recordStatusToText(RecordStatus status)
{
    return status == RecordStatus::Active
        ? QStringLiteral("ACTIVE")
        : QStringLiteral("INACTIVE");
}

inline RecordStatus recordStatusFromText(const QString &text)
{
    return text.compare(QStringLiteral("ACTIVE"), Qt::CaseInsensitive) == 0
        || text == QStringLiteral("1")
        ? RecordStatus::Active
        : RecordStatus::Inactive;
}

inline QString testOutcomeToText(TestOutcome outcome)
{
    switch (outcome) {
    case TestOutcome::Pass:
        return QStringLiteral("PASS");
    case TestOutcome::Fail:
        return QStringLiteral("FAIL");
    case TestOutcome::Pending:
    default:
        return QStringLiteral("PENDING");
    }
}

inline TestOutcome testOutcomeFromText(const QString &text)
{
    if (text.compare(QStringLiteral("PASS"), Qt::CaseInsensitive) == 0)
        return TestOutcome::Pass;
    if (text.compare(QStringLiteral("FAIL"), Qt::CaseInsensitive) == 0)
        return TestOutcome::Fail;
    return TestOutcome::Pending;
}

inline QString contactChannelToText(ContactChannel channel)
{
    switch (channel) {
    case ContactChannel::Nc:
        return QStringLiteral("NC");
    case ContactChannel::No:
        return QStringLiteral("NO");
    case ContactChannel::None:
    default:
        return QString();
    }
}

inline ContactChannel contactChannelFromText(const QString &text)
{
    if (text.compare(QStringLiteral("NC"), Qt::CaseInsensitive) == 0)
        return ContactChannel::Nc;
    if (text.compare(QStringLiteral("NO"), Qt::CaseInsensitive) == 0)
        return ContactChannel::No;
    return ContactChannel::None;
}

inline QString userRoleToText(UserRole role)
{
    return role == UserRole::Administrator
        ? QStringLiteral("admin")
        : QStringLiteral("operator");
}

inline UserRole userRoleFromText(const QString &text)
{
    return text.compare(QStringLiteral("admin"), Qt::CaseInsensitive) == 0
        ? UserRole::Administrator
        : UserRole::Operator;
}

#endif // MODELENUMS_H
