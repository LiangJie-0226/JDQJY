/**
 * @file MeasureRecord.cpp
 * @brief MeasureRecord 模型实现文件
 *
 * 实现 MeasureRecord 类的构造函数，初始化基类 QObject。
 * 成员变量通过类内初始值设置默认值（含 slot=-1）。
 *
 * Author : LiangJie
 * Created: 2026-08-08
 */
#include "model/MeasureRecord.h"

/**
 * @brief 构造 MeasureRecord 实例
 * @param parent 父对象指针，默认为 nullptr
 */
MeasureRecord::MeasureRecord(QObject *parent)
    : QObject(parent)
{
}
