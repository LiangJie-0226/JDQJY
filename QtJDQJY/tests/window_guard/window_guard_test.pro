QT += core gui widgets network serialport sql printsupport xml quick quickcontrols2 testlib
CONFIG += console testcase c++17
CONFIG -= debug_and_release app_bundle
TARGET = window_guard_test
TEMPLATE = app
# 上位机源文件清单与其它需要整机的测试工程共用；新增上位机源文件只在 host_sources.pri 登记。
include(../common/host_sources.pri)
SOURCES += window_guard_test.cpp
# QML 页面已随 relay.qrc 打包（前缀 /qml）。
RESOURCES += ../../resource/relay.qrc
# Application.cpp 用到 gdi32 的画刷接口；dwmapi 来自窗口边框自绘。
win32: LIBS += -ldwmapi -lgdi32
isEmpty(BUILD_ROOT): BUILD_ROOT = $$clean_path($$PWD/../../build/window-guard-qa)
DESTDIR = $$BUILD_ROOT
OBJECTS_DIR = $$BUILD_ROOT/.obj
MOC_DIR = $$BUILD_ROOT/.moc
RCC_DIR = $$BUILD_ROOT/.rcc
