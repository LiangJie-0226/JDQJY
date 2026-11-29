QT += core serialport sql testlib
CONFIG += console testcase c++17
CONFIG -= app_bundle debug_and_release
TEMPLATE = app
TARGET = power_supply_simulation_test
INCLUDEPATH += ../../src
SOURCES += power_supply_simulation_test.cpp ../../src/service/PowerSupplyService.cpp \
 ../../src/util/Settings.cpp ../../src/util/SettingMeta.cpp ../../src/persist/Database.cpp \
 ../../src/persist/Repository/SystemConfigRepo.cpp ../../src/persist/Repository/SystemConfigAuditRepo.cpp \
 ../../src/util/Logger.cpp
HEADERS += ../../src/service/PowerSupplyService.h
DESTDIR = $$clean_path($$PWD/../../build/6.10.2/power-simulation-qa)
OBJECTS_DIR = $$DESTDIR/.obj-unit
MOC_DIR = $$DESTDIR/.moc-unit
RCC_DIR = $$DESTDIR/.rcc-unit

SOURCES += ../../src/persist/TransactionGuard.cpp
HEADERS += ../../src/persist/Database.h
