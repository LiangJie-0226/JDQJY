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

isEmpty(BUILD_ROOT) {
    BUILD_ROOT = $$clean_path($$PWD/../../build/6.10.2)
}
DESTDIR = $$BUILD_ROOT
OBJECTS_DIR = $$BUILD_ROOT/.obj/tests/connection
MOC_DIR = $$BUILD_ROOT/.moc/tests/connection
RCC_DIR = $$BUILD_ROOT/.rcc/tests/connection
UI_DIR = $$BUILD_ROOT/.ui/tests/connection
