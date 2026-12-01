# -------------------------------------------------
# BoardSimulator - 下位机（板卡）模拟器
#
# 模拟 1~8 块嵌入式板卡接入 Qt 上位机：心跳认槽、应答启动链、
# 按冻结计划生成继电器试验的状态与指标数据。
#
# 构建：用 Qt Creator 打开本文件
# 运行：script\run.ps1（只运行，不构建）
# IDE: Qt Creator (Qt 6.x, MinGW)
# -------------------------------------------------
QT += core network
QT -= gui
CONFIG += console c++17 utf8_source
CONFIG -= app_bundle

TEMPLATE = app
TARGET = BoardSimulator

# 协议编解码、指标数据源和板卡状态机不依赖界面，可被集成测试直接引用。
HEADERS += bacp_frame.h board_simulator.h metric_source.h
SOURCES += main.cpp bacp_frame.cpp board_simulator.cpp metric_source.cpp

# 输出位置采用 qmake 的默认行为：生成在运行 qmake 的构建目录里（Qt Creator 下即它的构建目录），
# Windows 上 release 构建在构建目录的 release\ 子目录、debug 构建在 debug\ 子目录。
# 模拟器是独立工具，不写入上位机的 build 目录；需要把它放到别处的脚本（构建脚本、测试运行器）自行复制。
