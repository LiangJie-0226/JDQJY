QT += core gui sql printsupport
CONFIG += console c++17
CONFIG -= app_bundle
TEMPLATE = app
TARGET = report_chain_test

INCLUDEPATH += ../../src

SOURCES += \
    report_chain_test.cpp \
    ../../src/persist/Database.cpp \
    ../../src/persist/TransactionGuard.cpp \
    ../../src/persist/Schema.cpp \
    ../../src/persist/Repository/CalibTaskRepo.cpp \
    ../../src/persist/Repository/MeasureRecordRepo.cpp \
    ../../src/persist/Repository/SubTaskRepo.cpp \
    ../../src/persist/Repository/SubTaskMetricRuleRepo.cpp \
    ../../src/persist/Repository/TemplateMetricRepo.cpp \
    ../../src/service/TaskMetricService.cpp \
    ../../src/service/ArchiveService.cpp \
    ../../src/service/ReportService.cpp \
    ../../src/util/Settings.cpp \
    ../../src/util/SettingMeta.cpp \
    ../../src/persist/Repository/SystemConfigRepo.cpp \
    ../../src/persist/Repository/SystemConfigAuditRepo.cpp \
    ../../src/util/Logger.cpp

HEADERS += \
    ../../src/model/CalibTask.h \
    ../../src/model/MeasureRecord.h \
    ../../src/model/TemplateItem.h \
    ../../src/model/TemplateItemConfig.h \
    ../../src/model/ModelEnums.h \
    ../../src/model/RelayTestProfile.h \
    ../../src/model/SubTask.h \
    ../../src/persist/DaoHelper.h \
    ../../src/persist/Database.h \
    ../../src/persist/Schema.h \
    ../../src/persist/TransactionGuard.h \
    ../../src/persist/Repository/CalibTaskRepo.h \
    ../../src/persist/Repository/MeasureRecordRepo.h \
    ../../src/persist/Repository/SubTaskRepo.h \
    ../../src/persist/Repository/SubTaskMetricRuleRepo.h \
    ../../src/service/TaskMetricService.h \
    ../../src/service/ReportService.h \
    ../../src/util/Logger.h

RESOURCES += ../../resource/relay.qrc

DESTDIR = $$clean_path($$PWD/../../build/6.10.2)
OBJECTS_DIR = $$clean_path($$PWD/../../build/6.10.2/tests/report_chain/.obj)
MOC_DIR = $$clean_path($$PWD/../../build/6.10.2/tests/report_chain/.moc)
RCC_DIR = $$clean_path($$PWD/../../build/6.10.2/tests/report_chain/.rcc)

SOURCES += ../../src/service/HistoryService.cpp
HEADERS += ../../src/service/HistoryService.h
