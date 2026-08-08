QT += core network
CONFIG += console c++17
CONFIG -= app_bundle
TEMPLATE = app
TARGET = tcp_connection_test

INCLUDEPATH += ../../src

SOURCES += \
    tcp_connection_test.cpp \
    ../../src/comm/DeviceConnectionService.cpp \
    ../../src/comm/TcpLink.cpp \
    ../../src/protocol/BacpHeartbeatCodec.cpp

HEADERS += \
    ../../src/comm/DeviceConnectionService.h \
    ../../src/comm/LinkBase.h \
    ../../src/comm/TcpLink.h \
    ../../src/protocol/BacpHeartbeatCodec.h

DESTDIR = build
OBJECTS_DIR = build/.obj
MOC_DIR = build/.moc
RCC_DIR = build/.rcc
UI_DIR = build/.ui
