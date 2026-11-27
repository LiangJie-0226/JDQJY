# 作者 Liangjie；创建日期：2026-10-29。身份弹窗资源与交互验证。
QT += core gui qml quick quickcontrols2 network serialport testlib
CONFIG += console testcase c++17
CONFIG -= debug_and_release
TARGET = tst_identityui
TEMPLATE = app
INCLUDEPATH += ../../src/identity
SOURCES += tst_identityui.cpp ../../src/identity/BacpBoardIdentityCodec.cpp ../../src/identity/BoardIdentityService.cpp
HEADERS += ../../src/identity/BacpBoardIdentityCodec.h ../../src/identity/BoardIdentityService.h
RESOURCES += ../../qml/qml.qrc
