QT += core gui widgets sql testlib quickwidgets quickcontrols2
CONFIG += console c++17 testcase
CONFIG -= app_bundle
TEMPLATE = app
TARGET = workbench_report_ui_test

win32: LIBS += -ldwmapi

INCLUDEPATH += ../../src

SOURCES += \
    workbench_report_ui_test.cpp \
    ../../src/persist/Database.cpp \
    ../../src/persist/TransactionGuard.cpp \
    ../../src/persist/Repository/MeasureRecordRepo.cpp \
    ../../src/persist/Repository/SubTaskRepo.cpp \
    ../../src/persist/Repository/SubTaskMetricRuleRepo.cpp \
    ../../src/service/TaskMetricService.cpp \
    ../../src/ui/view/TaskMetricDialog.cpp \
    ../../src/ui/widget/RelayWorkstationCard.cpp \
    ../../src/util/WindowChrome.cpp

HEADERS += \
    ../../src/model/MeasureRecord.h \
    ../../src/model/RelayTestProfile.h \
    ../../src/model/SubTask.h \
    ../../src/persist/DaoHelper.h \
    ../../src/persist/Database.h \
    ../../src/persist/TransactionGuard.h \
    ../../src/persist/Repository/MeasureRecordRepo.h \
    ../../src/persist/Repository/SubTaskRepo.h \
    ../../src/persist/Repository/SubTaskMetricRuleRepo.h \
    ../../src/service/TaskMetricService.h \
    ../../src/ui/Theme.h \
    ../../src/ui/view/TaskMetricDialog.h \
    ../../src/ui/widget/RelayWorkstationCard.h \
    ../../src/util/WindowChrome.h

isEmpty(BUILD_ROOT) {
    BUILD_ROOT = $$clean_path($$PWD/../../build/6.10.2)
} else {
    BUILD_ROOT = $$clean_path($$BUILD_ROOT)
}
DESTDIR = $$BUILD_ROOT
OBJECTS_DIR = $$BUILD_ROOT/tests/ui/.obj
MOC_DIR = $$BUILD_ROOT/tests/ui/.moc
RCC_DIR = $$BUILD_ROOT/tests/ui/.rcc


SOURCES += ../../src/util/Settings.cpp ../../src/util/SettingMeta.cpp \
           ../../src/persist/Repository/SystemConfigRepo.cpp \
           ../../src/persist/Repository/SystemConfigAuditRepo.cpp
metricQml.files = ../../resource/qml/TaskMetrics.qml \
                  ../../resource/qml/common/UiMetrics.qml \
                  ../../resource/qml/common/IndustrialPanel.qml \
                  ../../resource/qml/common/IndustrialButton.qml \
                  ../../resource/qml/common/IndustrialComboBox.qml \
                  ../../resource/qml/common/IndustrialSurface.qml \
                  ../../resource/qml/common/ResultBadge.qml
metricQml.prefix = /qml
metricQml.base = ../../resource/qml
RESOURCES += metricQml
INCLUDEPATH += ../../src/ui
SOURCES += ../../src/ui/widget/ElidedLabel.cpp
HEADERS += ../../src/ui/widget/ElidedLabel.h
