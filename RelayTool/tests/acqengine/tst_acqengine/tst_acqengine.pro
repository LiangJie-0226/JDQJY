QT += core testlib concurrent network
CONFIG += console testcase
CONFIG -= app_bundle
TEMPLATE = app
TARGET = tst_acqengine
INCLUDEPATH += ../../../src ../../../src/engine ../../../Lib/JY5320/include
SOURCES += tst_acqengine.cpp ../../../src/engine/AcquisitionEngine.cpp
HEADERS += ../../../src/engine/AcquisitionEngine.h
# 部署模拟设备DLL到测试exe旁（NativeApi按EXE目录加载JY5320Core.dll）
win32: QMAKE_POST_LINK += $$QMAKE_COPY ../mock_dll/release/JY5320Core.dll $$shell_quote($$OUT_PWD/release/JY5320Core.dll)
