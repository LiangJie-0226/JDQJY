# 作者 Liangjie；创建日期：2026-10-29。身份协议及TCP回环测试。
QT += core network serialport testlib
CONFIG += console testcase c++17
TEMPLATE = app
TARGET = tst_identity
INCLUDEPATH += ../../src/identity
SOURCES += tst_identity.cpp ../../src/identity/BacpBoardIdentityCodec.cpp ../../src/identity/BoardIdentityService.cpp
HEADERS += ../../src/identity/BacpBoardIdentityCodec.h ../../src/identity/BoardIdentityService.h
