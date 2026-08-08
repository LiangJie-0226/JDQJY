/**
 * @file Measurement.cpp
 * @brief 单次测量数据模型实现文件
 *
 * 实现 Measurement 类的构造函数，初始化基类 QObject。
 */
#include "Measurement.h"

/**
 * @brief 构造 Measurement 实例
 * @param parent 父对象指针，默认为 nullptr
 *
 * 成员变量通过类内初始值设置默认值（id 与 resultId 为 -1，其余为 0 / false / 空）。
 */
Measurement::Measurement(QObject *parent)
    : QObject(parent)
{
}
