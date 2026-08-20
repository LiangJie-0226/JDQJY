QT += core
CONFIG += console c++17
CONFIG -= app_bundle
TEMPLATE = app
TARGET = bacp_codec_test

INCLUDEPATH += ../../src

SOURCES += \
    bacp_codec_test.cpp \
    ../../src/protocol/BacpRelayTestCodec.cpp \
    ../../src/protocol/BacpRelayTestPlanCodec.cpp

HEADERS += \
    ../../src/protocol/BacpRelayTestCodec.h \
    ../../src/protocol/BacpRelayTestPlanCodec.h \
    ../../src/model/RelayTestProfile.h

isEmpty(BUILD_ROOT) {
    BUILD_ROOT = $$clean_path($$PWD/../../build/6.10.2)
}
DESTDIR = $$BUILD_ROOT
OBJECTS_DIR = $$BUILD_ROOT/.obj/tests/codec
MOC_DIR = $$BUILD_ROOT/.moc/tests/codec
RCC_DIR = $$BUILD_ROOT/.rcc/tests/codec
