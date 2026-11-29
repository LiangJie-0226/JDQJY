# -------------------------------------------------
# BoardSimulator - 下位机（板卡）模拟器
#
# 模拟 1~8 块嵌入式板卡接入 Qt 上位机：心跳认槽、应答启动链、
# 按冻结计划生成继电器试验的状态与指标数据。
#
# 构建：tools\build-board-simulator.ps1（或用 Qt Creator 直接打开本文件）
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

# 统一输出到项目 build/6.10.2（与上位机及测试程序一致），可通过 BUILD_ROOT 覆盖。
isEmpty(BUILD_ROOT) {
    BUILD_ROOT = $$clean_path($$PWD/../../build/6.10.2)
} else {
    BUILD_ROOT = $$clean_path($$BUILD_ROOT)
}
DESTDIR     = $$BUILD_ROOT
OBJECTS_DIR = $$BUILD_ROOT/tools/BoardSimulator/.obj
MOC_DIR     = $$BUILD_ROOT/tools/BoardSimulator/.moc
RCC_DIR     = $$BUILD_ROOT/tools/BoardSimulator/.rcc
UI_DIR      = $$BUILD_ROOT/tools/BoardSimulator/.ui
