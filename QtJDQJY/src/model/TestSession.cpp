/**
 * @file TestSession.cpp
 * @brief 测试会话数据模型实现文件
 *
 * 实现 TestSession 类的构造函数，初始化基类 QObject。
 */
#include "TestSession.h"

/**
 * @brief 构造 TestSession 实例
 * @param parent 父对象指针，默认为 nullptr
 *
 * 成员变量通过类内初始值设置默认值（id 类字段为 -1，环境参数为 0.0，字符串为空）。
 */
TestSession::TestSession(QObject *parent)
    : QObject(parent)
{
}
