# -------------------------------------------------
# RelayTesterHost - Qt 6.x qmake project
# IDE: Qt Creator (open this file directly)
# -------------------------------------------------
QT += core gui widgets network serialport sql printsupport xml quick quickcontrols2

CONFIG += c++17
CONFIG += utf8_source

TARGET  = RelayTesterHost
TEMPLATE = app
VERSION = 1.0.0
DEFINES += APP_VERSION=\\\"$$VERSION\\\"

# 目录结构
INCLUDEPATH += \
    src \
    src/app \
    src/comm \
    src/model \
    src/service \
    src/persist \
    src/ui \
    src/util

# 显式列举所有源码：新增文件必须登记到本清单，避免死代码被静默编译
SOURCES += \
    src/main.cpp \
    src/app/Application.cpp \
    src/comm/DeviceConnectionService.cpp \
    src/comm/TcpLink.cpp \
    src/persist/Database.cpp \
    src/persist/TransactionGuard.cpp \
    src/persist/Schema.cpp \
    src/persist/Repository/CalibTaskRepo.cpp \
    src/persist/Repository/MeasureRecordRepo.cpp \
    src/persist/Repository/SubTaskRepo.cpp \
    src/persist/Repository/SubTaskMetricRuleRepo.cpp \
    src/persist/Repository/SystemConfigAuditRepo.cpp \
    src/persist/Repository/SystemConfigRepo.cpp \
    src/persist/Repository/TemplateRepo.cpp \
    src/persist/Repository/TemplateMetricRepo.cpp \
    src/persist/Repository/TemplateCaseLinkRepo.cpp \
    src/persist/Repository/TestCaseRepo.cpp \
    src/persist/Repository/UserRepo.cpp \
    src/protocol/BacpHeartbeatCodec.cpp \
    src/protocol/BacpProtocolFormatter.cpp \
    src/protocol/BacpRelayTestCodec.cpp \
    src/protocol/BacpRelayTestPlanCodec.cpp \
    src/service/AuthService.cpp \
    src/service/HistoryService.cpp \
    src/service/PowerSupplyService.cpp \
    src/service/RelayTestProfileService.cpp \
    src/service/RelayTestCommandService.cpp \
    src/service/RelayTestWorkflowService.cpp \
    src/service/ReportService.cpp \
    src/service/TemplateService.cpp \
    src/service/TestCaseService.cpp \
    src/service/TestCaseXmlCodec.cpp \
    src/service/TaskMetricService.cpp \
    src/ui/MainWindow.cpp \
    src/ui/view/HistoryView.cpp \
    src/ui/view/LoginDialog.cpp \
    src/ui/view/SettingsView.cpp \
    src/ui/view/TaskExecuteView.cpp \
    src/ui/view/TaskMetricDialog.cpp \
    src/ui/view/TemplateEditDialog.cpp \
    src/ui/view/TemplateView.cpp \
    src/ui/view/TestCaseEditDialog.cpp \
    src/ui/view/TestCaseView.cpp \
    src/util/Logger.cpp \
    src/util/SettingMeta.cpp \
    src/util/Settings.cpp \
    src/util/ThemeManager.cpp \
    src/util/WindowChrome.cpp

HEADERS += \
    src/app/Application.h \
    src/ui/widget/IndustrialFilePicker.h \
    src/comm/DeviceConnectionService.h \
    src/comm/LinkBase.h \
    src/comm/TcpLink.h \
    src/model/CalibTask.h \
    src/model/MeasureRecord.h \
    src/model/ModelEnums.h \
    src/model/SubTask.h \
    src/model/RelayTemplate.h \
    src/model/RelayTestProfile.h \
    src/model/TemplateCaseMetricSelection.h \
    src/model/TemplateItem.h \
    src/model/TemplateItemConfig.h \
    src/model/TestCase.h \
    src/model/TestPlan.h \
    src/model/User.h \
    src/persist/Database.h \
    src/persist/DaoHelper.h \
    src/persist/TransactionGuard.h \
    src/persist/Schema.h \
    src/persist/Repository/CalibTaskRepo.h \
    src/persist/Repository/MeasureRecordRepo.h \
    src/persist/Repository/SubTaskRepo.h \
    src/persist/Repository/SubTaskMetricRuleRepo.h \
    src/persist/Repository/SystemConfigAuditRepo.h \
    src/persist/Repository/SystemConfigRepo.h \
    src/persist/Repository/TemplateRepo.h \
    src/persist/Repository/TemplateMetricRepo.h \
    src/persist/Repository/TemplateCaseLinkRepo.h \
    src/persist/Repository/TestCaseRepo.h \
    src/persist/Repository/UserRepo.h \
    src/protocol/BacpHeartbeatCodec.h \
    src/protocol/BacpProtocolFormatter.h \
    src/protocol/BacpRelayTestCodec.h \
    src/protocol/BacpRelayTestPlanCodec.h \
    src/service/AuthService.h \
    src/service/HistoryService.h \
    src/service/PowerSupplyService.h \
    src/service/RelayTestProfileService.h \
    src/service/RelayTestCommandService.h \
    src/service/RelayTestWorkflowService.h \
    src/service/ReportService.h \
    src/service/TemplateService.h \
    src/service/TestCaseService.h \
    src/service/TestCaseXmlCodec.h \
    src/service/TaskMetricService.h \
    src/ui/MainWindow.h \
    src/ui/Theme.h \
    src/ui/view/HistoryView.h \
    src/ui/view/LoginDialog.h \
    src/ui/view/SettingsView.h \
    src/ui/view/TaskExecuteView.h \
    src/ui/view/TaskMetricDialog.h \
    src/ui/view/TemplateEditDialog.h \
    src/ui/view/TemplateView.h \
    src/ui/view/TestCaseEditDialog.h \
    src/ui/view/TestCaseView.h \
    src/util/Logger.h \
    src/util/SettingMeta.h \
    src/util/Settings.h \
    src/util/ThemeManager.h \
    src/util/WindowChrome.h

# 资源
RESOURCES += resource/relay.qrc
workbenchQml.files = resource/qml/common/IndustrialTextArea.qml resource/qml/common/IndustrialTextField.qml resource/qml/common/IndustrialCheckBox.qml resource/qml/common/IndustrialComboBox.qml resource/qml/common/IndustrialTab.qml resource/qml/common/IndustrialSurface.qml resource/qml/common/ResultBadge.qml resource/qml/common/IndustrialPanel.qml resource/qml/common/StationBadge.qml resource/qml/common/SettingsField.qml resource/qml/HomePage.qml resource/qml/common/IndustrialButton.qml resource/qml/common/ActionDialog.qml resource/qml/MainPage.qml resource/qml/WorkbenchToolbar.qml resource/qml/LoginPage.qml resource/qml/MainNavigation.qml resource/qml/common/UiMetrics.qml resource/qml/SlotConfiguration.qml resource/qml/WorkstationOverview.qml resource/qml/TaskMetrics.qml resource/qml/HistoryReports.qml resource/qml/TestCaseEditor.qml resource/qml/TestCases.qml resource/qml/RelayModels.qml resource/qml/RelayModelBasics.qml resource/qml/RelayModelCases.qml resource/qml/RelayModelMetrics.qml resource/qml/RelayModelEditor.qml resource/qml/SystemConfiguration.qml resource/qml/SystemInformation.qml resource/qml/SettingsNavigation.qml resource/qml/UserManagement.qml resource/qml/CommunicationLog.qml resource/qml/MainStatus.qml resource/qml/MainHeader.qml resource/qml/StartupError.qml resource/qml/common/KeyboardAvoidance.qml resource/qml/SettingsPage.qml resource/qml/WorkbenchPage.qml
workbenchQml.prefix = /qml
workbenchQml.base = resource/qml
RESOURCES += workbenchQml

# Windows 图标与元信息
win32 {
    # app.ico 同时作为 exe 内嵌图标（RC_ICONS）和运行时静态文件（由打包脚本复制）
    # 替换图标只需覆盖 resource/icons/app.ico 后重新打包
    RC_ICONS = $$_PRO_FILE_PWD_/resource/icons/app.ico
    QMAKE_TARGET_DESCRIPTION = "继电器智能校验装置上位机"
    QMAKE_TARGET_COMPANY = "YourCompany"
    QMAKE_TARGET_PRODUCT = "RelayTesterHost"
    # WindowChrome::applyTitleBar 使用 DWM API
    LIBS += -ldwmapi -lgdi32
}

# Linux：编译时写入 RPATH=$ORIGIN/lib，运行时优先从 lib/ 加载 Qt .so
# Ubuntu 便携打包脚本会把 Qt 库复制到 lib/
linux {
    QMAKE_LFLAGS += -Wl,-rpath,\'\$$ORIGIN/lib\'
}

# 统一输出目录：固定使用项目 build/6.10.2。
# Qt Creator、命令行脚本和 CI 均默认输出到该目录；仍可通过 BUILD_ROOT 显式覆盖。
isEmpty(BUILD_ROOT) {
    BUILD_ROOT = $$clean_path($$PWD/build/6.10.2)
} else {
    BUILD_ROOT = $$clean_path($$BUILD_ROOT)
}
DESTDIR     = $$BUILD_ROOT
OBJECTS_DIR = $$BUILD_ROOT/.obj
MOC_DIR     = $$BUILD_ROOT/.moc
RCC_DIR     = $$BUILD_ROOT/.rcc
UI_DIR      = $$BUILD_ROOT/.ui

# 测试案例XML部署：仓库 data/testcases 随编译同步到输出根目录 data/testcases/。
# 数据库只存相对路径（testcases/xxx.xml），运行时按 exe 所在目录解析，
# 因此输出根目录缺这些文件时案例加载会失败。逐文件依赖跟踪：XML 更新或
# 输出缺失时下一次 make 即自动补齐，无需重新链接。
DEPLOY_TESTCASE_XMLS = $$files($$PWD/data/testcases/*.xml)
!mkpath($$BUILD_ROOT/data/testcases): error(Cannot create the test case deployment directory)
for(testcaseXml, DEPLOY_TESTCASE_XMLS) {
    testcaseName = $$basename(testcaseXml)
    testcaseOutput = $$BUILD_ROOT/data/testcases/$$testcaseName
    testcaseTarget = deploy_case_$$replace(testcaseName, [^A-Za-z0-9], _)
    $${testcaseTarget}.target = $$testcaseOutput
    $${testcaseTarget}.depends = $$testcaseXml
    $${testcaseTarget}.commands = $$QMAKE_COPY $$shell_quote($$shell_path($$testcaseXml)) $$shell_quote($$shell_path($$testcaseOutput))
    QMAKE_EXTRA_TARGETS += $$testcaseTarget
    PRE_TARGETDEPS += $$testcaseOutput
}

# 发布模式额外优化
CONFIG(release, debug|release) {
    DEFINES += QT_NO_DEBUG_OUTPUT
    QMAKE_CXXFLAGS_RELEASE += -O2
}

# 调试模式
CONFIG(debug, debug|release) {
    DEFINES += QT_DEBUG
}
