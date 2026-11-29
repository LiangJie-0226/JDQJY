QT += core gui widgets network serialport sql printsupport xml quick quickcontrols2 testlib
CONFIG += console testcase c++17
CONFIG -= debug_and_release app_bundle
DEFINES += QT_NO_DEBUG_OUTPUT
TARGET = acceptance_test
TEMPLATE = app
# 上位机源文件清单与其它需要整机的测试工程共用；新增上位机源文件只在 host_sources.pri 登记。
include(../common/host_sources.pri)
SOURCES += acceptance_test.cpp
INCLUDEPATH += ../../tools/BoardSimulator
SOURCES += ../../tools/BoardSimulator/board_simulator.cpp ../../tools/BoardSimulator/metric_source.cpp ../../tools/BoardSimulator/bacp_frame.cpp
HEADERS += ../../tools/BoardSimulator/board_simulator.h
RESOURCES += ../../resource/relay.qrc
win32: LIBS += -ldwmapi -lgdi32 -lpsapi
isEmpty(BUILD_ROOT): BUILD_ROOT = $$clean_path($$PWD/../../build/acceptance-qa)
DESTDIR = $$BUILD_ROOT
OBJECTS_DIR = $$BUILD_ROOT/.obj
MOC_DIR = $$BUILD_ROOT/.moc
RCC_DIR = $$BUILD_ROOT/.rcc
