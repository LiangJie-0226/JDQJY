#pragma once

#include <QPointF>
#include <QString>
#include <QUrl>
#include <QVector>

/** @file engine/CsvExporter.h —— 屏幕 CSV 导出（列名/编码/对齐规则集中于此，可单测）。 */

class CsvExporter {
public:
    /** @brief 把通道序列写为多列 CSV（Index,Time_s,AIxx_V/_A；UTF-8；各通道按时间双指针对齐）。
     * 纯函数：不触任何全局/成员状态，主线程与导出线程均可调用。 */
    static bool writeCsvFile(const QString& path, double t0, double t1, const QVector<int>& channels,
                             const QVector<QVector<QPointF>>& series, int iRefChannel, double rate);
};
