QT += core sql
CONFIG += console c++17
CONFIG -= app_bundle
TEMPLATE = app
TARGET = persist_smoke_test

INCLUDEPATH += ../../src

SOURCES += \
    persist_smoke_test.cpp \
    ../../src/persist/Database.cpp \
    ../../src/persist/Schema.cpp \
    ../../src/persist/TransactionGuard.cpp \
    ../../src/persist/Repository/CalibTaskRepo.cpp \
    ../../src/persist/Repository/MeasureRecordRepo.cpp \
    ../../src/persist/Repository/SubTaskRepo.cpp \
    ../../src/persist/Repository/UserRepo.cpp \
    ../../src/service/AuthService.cpp \
    ../../src/util/Logger.cpp

HEADERS += \
    ../../src/model/CalibTask.h \
    ../../src/model/MeasureRecord.h \
    ../../src/model/SubTask.h \
    ../../src/model/ModelEnums.h \
    ../../src/persist/Database.h \
    ../../src/persist/DaoHelper.h \
    ../../src/persist/Schema.h \
    ../../src/persist/TransactionGuard.h \
    ../../src/persist/Repository/CalibTaskRepo.h \
    ../../src/persist/Repository/MeasureRecordRepo.h \
    ../../src/persist/Repository/SubTaskRepo.h \
    ../../src/persist/Repository/UserRepo.h \
    ../../src/service/AuthService.h \
    ../../src/util/Logger.h

RESOURCES += ../../resource/relay.qrc

isEmpty(BUILD_ROOT) {
    BUILD_ROOT = $$clean_path($$PWD/../../build/6.10.2)
}
DESTDIR = $$BUILD_ROOT
OBJECTS_DIR = $$BUILD_ROOT/.obj/tests/persist
MOC_DIR = $$BUILD_ROOT/.moc/tests/persist
RCC_DIR = $$BUILD_ROOT/.rcc/tests/persist
