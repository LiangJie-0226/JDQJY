/**
 * @file SubTaskRepo.h
 * @brief SubTaskRepo 声明：sub_task 表 CRUD（含槽位 slot）。
 *
 * Author : LiangJie
 * Created: 2026-08-08
 */
#pragma once
#include <QObject>
#include <QString>
#include <QStringList>

class SubTask;
class QSqlQuery;

class SubTaskRepo : public QObject
{
    Q_OBJECT
public:
    explicit SubTaskRepo(QObject *parent = nullptr) : QObject(parent) {}

    /* 创建并写入一条 sub_task（自动生成 UUID，写入 slot）。返回主键 id。 */
    QString insert(SubTask *task);
    /* 更新已存在记录（result / 计数 / 时间 / slot）。 */
    bool update(SubTask *task);
    bool getById(const QString &id, SubTask *out);
    /* 标记完成并写入结果与时间。 */
    bool markFinished(const QString &id, const QString &result,
                      int passCount, int failCount, int failItems);
    /* 按槽位查询某批次的子任务 id 列表（用于路由/追溯）。 */
    QStringList idsBySlot(int slot);
    /* 某批次下是否存在指定槽位的未完成任务。 */
    bool hasPending(int calibTaskId, int slot);
};
