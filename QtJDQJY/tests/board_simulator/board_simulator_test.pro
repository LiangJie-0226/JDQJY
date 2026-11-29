# 下位机板卡模拟器与上位机真实服务（连接、命令、工作流、持久化）的TCP回环闭环验证。
QT += core network serialport sql testlib xml
CONFIG += console testcase c++17 utf8_source
CONFIG -= debug_and_release app_bundle
TEMPLATE = app
TARGET = board_simulator_test
INCLUDEPATH += ../../src ../../tools/BoardSimulator
SOURCES += board_simulator_test.cpp

# 模拟器核心（不含控制台入口）。
SOURCES += ../../tools/BoardSimulator/bacp_frame.cpp
HEADERS += ../../tools/BoardSimulator/bacp_frame.h
SOURCES += ../../tools/BoardSimulator/metric_source.cpp
HEADERS += ../../tools/BoardSimulator/metric_source.h
SOURCES += ../../tools/BoardSimulator/board_simulator.cpp
HEADERS += ../../tools/BoardSimulator/board_simulator.h

# 被验证的上位机真实链路。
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

# 真实案例解析器：用仓库自带的三个案例XML生成与工作台一致的执行计划。
SOURCES += ../../src/service/RelayTestProfileService.cpp
HEADERS += ../../src/service/RelayTestProfileService.h
SOURCES += ../../src/service/TestCaseService.cpp
HEADERS += ../../src/service/TestCaseService.h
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

RESOURCES += ../../resource/relay.qrc

# 统一输出到项目 build/6.10.2；测试 exe 与上位机同目录，产品代码才能按
# “exe目录/data/testcases/”解析案例XML。
isEmpty(BUILD_ROOT): BUILD_ROOT = $$clean_path($$PWD/../../build/6.10.2)
DESTDIR = $$BUILD_ROOT
OBJECTS_DIR = $$BUILD_ROOT/tests/board_simulator/.obj
MOC_DIR = $$BUILD_ROOT/tests/board_simulator/.moc
RCC_DIR = $$BUILD_ROOT/tests/board_simulator/.rcc

# 案例XML部署：与上位机工程同一规则，保证只构建本测试时案例文件也存在。
DEPLOY_TESTCASE_XMLS = $$files($$clean_path($$PWD/../../data/testcases)/*.xml)
!mkpath($$BUILD_ROOT/data/testcases): error(Cannot create the test case deployment directory)
for(testcaseXml, DEPLOY_TESTCASE_XMLS) {
    testcaseName = $$basename(testcaseXml)
    testcaseOutput = $$BUILD_ROOT/data/testcases/$$testcaseName
    testcaseTarget = simtest_case_$$replace(testcaseName, [^A-Za-z0-9], _)
    $${testcaseTarget}.target = $$testcaseOutput
    $${testcaseTarget}.depends = $$testcaseXml
    $${testcaseTarget}.commands = $$QMAKE_COPY $$shell_quote($$shell_path($$testcaseXml)) $$shell_quote($$shell_path($$testcaseOutput))
    QMAKE_EXTRA_TARGETS += $$testcaseTarget
    PRE_TARGETDEPS += $$testcaseOutput
}

SOURCES += ../../src/service/TaskRecoveryStore.cpp
HEADERS += ../../src/service/TaskRecoveryStore.h
