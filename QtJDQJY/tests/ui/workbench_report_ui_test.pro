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
    ../../src/persist/Repository/TemplateMetricRepo.cpp \
    ../../src/service/TaskMetricService.cpp \
    ../../src/service/ArchiveService.cpp \
    ../../src/ui/view/TaskMetricDialog.cpp \
    ../../src/util/WindowChrome.cpp

HEADERS += \
    ../../src/model/MeasureRecord.h \
    ../../src/model/TemplateItem.h \
    ../../src/model/TemplateItemConfig.h \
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
# QML 页面已随 relay.qrc 打包（前缀 /qml），这里不再单独登记。
RESOURCES += ../../resource/relay.qrc
INCLUDEPATH += ../../src/ui

HEADERS += ../../src/ui/widget/IndustrialFilePicker.h

SOURCES += ../../src/persist/Schema.cpp ../../src/persist/Repository/CalibTaskRepo.cpp

SOURCES += ../../src/util/Logger.cpp

# 批次复测载入与启动集合回归使用实际工作台和服务依赖。
QT += network serialport xml
SOURCES += ../../src/ui/view/TaskExecuteView.cpp ../../src/service/RelayTestProfileService.cpp
SOURCES += ../../src/service/TestCaseService.cpp ../../src/persist/Repository/TemplateRepo.cpp
SOURCES += ../../src/persist/Repository/TestCaseRepo.cpp ../../src/persist/Repository/TemplateCaseLinkRepo.cpp
HEADERS += ../../src/ui/view/TaskExecuteView.h ../../src/service/RelayTestProfileService.h ../../src/service/TestCaseService.h
SOURCES += ../../src/service/RelayTestWorkflowService.cpp
HEADERS += ../../src/service/RelayTestWorkflowService.h
SOURCES += ../../src/service/RelayTestCommandService.cpp
HEADERS += ../../src/service/RelayTestCommandService.h
SOURCES += ../../src/service/MeasurementWriter.cpp
HEADERS += ../../src/service/MeasurementWriter.h
SOURCES += ../../src/service/AuthService.cpp
HEADERS += ../../src/service/AuthService.h
SOURCES += ../../src/comm/DeviceConnectionService.cpp
HEADERS += ../../src/comm/DeviceConnectionService.h
SOURCES += ../../src/comm/TcpLink.cpp
HEADERS += ../../src/comm/TcpLink.h
HEADERS += ../../src/comm/LinkBase.h
SOURCES += ../../src/protocol/BacpRelayTestCodec.cpp
HEADERS += ../../src/protocol/BacpRelayTestCodec.h
SOURCES += ../../src/protocol/BacpRelayTestPlanCodec.cpp
HEADERS += ../../src/protocol/BacpRelayTestPlanCodec.h
SOURCES += ../../src/protocol/BacpHeartbeatCodec.cpp
HEADERS += ../../src/protocol/BacpHeartbeatCodec.h
SOURCES += ../../src/persist/Database.cpp
HEADERS += ../../src/persist/Database.h
SOURCES += ../../src/persist/Schema.cpp
HEADERS += ../../src/persist/Schema.h
SOURCES += ../../src/persist/TransactionGuard.cpp
HEADERS += ../../src/persist/TransactionGuard.h
SOURCES += ../../src/persist/Repository/CalibTaskRepo.cpp
HEADERS += ../../src/persist/Repository/CalibTaskRepo.h
SOURCES += ../../src/persist/Repository/SubTaskRepo.cpp
HEADERS += ../../src/persist/Repository/SubTaskRepo.h
SOURCES += ../../src/persist/Repository/MeasureRecordRepo.cpp
HEADERS += ../../src/persist/Repository/MeasureRecordRepo.h
SOURCES += ../../src/persist/Repository/SubTaskMetricRuleRepo.cpp
HEADERS += ../../src/persist/Repository/SubTaskMetricRuleRepo.h
SOURCES += ../../src/persist/Repository/UserRepo.cpp
HEADERS += ../../src/persist/Repository/UserRepo.h
SOURCES += ../../src/persist/Repository/SystemConfigRepo.cpp
HEADERS += ../../src/persist/Repository/SystemConfigRepo.h
SOURCES += ../../src/persist/Repository/SystemConfigAuditRepo.cpp
HEADERS += ../../src/persist/Repository/SystemConfigAuditRepo.h
SOURCES += ../../src/util/Settings.cpp
HEADERS += ../../src/util/Settings.h
SOURCES += ../../src/util/SettingMeta.cpp
HEADERS += ../../src/util/SettingMeta.h
SOURCES += ../../src/util/Logger.cpp
HEADERS += ../../src/util/Logger.h
HEADERS += ../../src/service/PowerSupplyService.h
SOURCES += ../../src/persist/Repository/TemplateRepo.cpp
HEADERS += ../../src/persist/Repository/TemplateRepo.h
SOURCES += ../../src/persist/Repository/TestCaseRepo.cpp
HEADERS += ../../src/persist/Repository/TestCaseRepo.h
SOURCES += ../../src/persist/Repository/TemplateCaseLinkRepo.cpp
HEADERS += ../../src/persist/Repository/TemplateCaseLinkRepo.h
SOURCES += ../../src/persist/Repository/TemplateMetricRepo.cpp
HEADERS += ../../src/persist/Repository/TemplateMetricRepo.h
HEADERS += ../../src/model/RelayTemplate.h
HEADERS += ../../src/model/TestCase.h
HEADERS += ../../src/model/TemplateItem.h
HEADERS += ../../src/model/TemplateItemConfig.h
SOURCES += ../../src/service/TaskRecoveryStore.cpp
HEADERS += ../../src/service/TaskRecoveryStore.h
SOURCES += ../../src/service/PowerSupplyService.cpp
SOURCES = $$unique(SOURCES)
HEADERS = $$unique(HEADERS)

QT += printsupport
SOURCES += ../../src/ui/view/HistoryView.cpp ../../src/service/HistoryService.cpp ../../src/service/ReportService.cpp
HEADERS += ../../src/ui/view/HistoryView.h ../../src/service/HistoryService.h ../../src/service/ReportService.h
SOURCES = $$unique(SOURCES)
HEADERS = $$unique(HEADERS)

# 工作台“停止试验”回归：模拟板卡经真实 TCP 接入上位机流程服务，接线方式与主窗口一致。
INCLUDEPATH += ../../tools/BoardSimulator
SOURCES += ../../tools/BoardSimulator/bacp_frame.cpp \
           ../../tools/BoardSimulator/metric_source.cpp \
           ../../tools/BoardSimulator/board_simulator.cpp
HEADERS += ../../tools/BoardSimulator/bacp_frame.h \
           ../../tools/BoardSimulator/metric_source.h \
           ../../tools/BoardSimulator/board_simulator.h
SOURCES = $$unique(SOURCES)
HEADERS = $$unique(HEADERS)
