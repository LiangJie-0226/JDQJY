/**
 * @file MeasureRecordRepo.h
 * @brief MeasureRecordRepo 声明：measure_record 表 CRUD（含槽位 slot）。
 *
 * Author : LiangJie
 * Created: 2026-08-08
 */
#pragma once
#include <QObject>
#include <QString>
#include <QList>

class MeasureRecord;

class MeasureRecordRepo : public QObject
{
    Q_OBJECT
public:
    explicit MeasureRecordRepo(QObject *parent = nullptr) : QObject(parent) {}

    /* 写入一条测量记录（含 slot）。返回自增主键 id（-1 失败）。 */
    qint64 insert(MeasureRecord *rec);
    bool getById(qint64 id, MeasureRecord *out);
    /* 某子任务全部测量记录（按轮次、指标排序）。 */
    QList<MeasureRecord *> listBySubTask(const QString &subTaskId, QObject *parent = nullptr);
    /* 按槽位追溯某批次下的测量记录 id 列表。 */
    QList<qint64> idsBySlot(int slot);
};
