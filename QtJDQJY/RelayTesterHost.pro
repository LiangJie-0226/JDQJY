# -------------------------------------------------
# RelayTesterHost - Qt 6.x qmake project
# IDE: Qt Creator (open this file directly)
# -------------------------------------------------
QT += core gui widgets network sql charts printsupport xml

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
    src/model/Measurement.cpp \
    src/model/RelayTemplate.cpp \
    src/model/TestSession.cpp \
    src/persist/Database.cpp \
    src/persist/Schema.cpp \
    src/persist/Repository/ResultRepo.cpp \
    src/persist/Repository/SessionRepo.cpp \
    src/persist/Repository/SystemConfigAuditRepo.cpp \
    src/persist/Repository/SystemConfigRepo.cpp \
    src/persist/Repository/TemplateRepo.cpp \
    src/persist/Repository/TestCaseRepo.cpp \
    src/persist/Repository/UserRepo.cpp \
    src/protocol/BacpHeartbeatCodec.cpp \
    src/service/AuthService.cpp \
    src/service/HistoryService.cpp \
    src/service/RelayTestProfileService.cpp \
    src/service/ReportService.cpp \
    src/service/TemplateService.cpp \
    src/service/TestCaseService.cpp \
    src/service/TestCaseXmlCodec.cpp \
    src/ui/MainWindow.cpp \
    src/ui/view/CreateTaskDialog.cpp \
    src/ui/view/HistoryView.cpp \
    src/ui/view/LoginDialog.cpp \
    src/ui/view/SessionDetailDialog.cpp \
    src/ui/view/SettingsView.cpp \
    src/ui/view/TaskExecuteView.cpp \
    src/ui/view/TemplateEditDialog.cpp \
    src/ui/view/TemplateView.cpp \
    src/ui/view/TestCaseEditDialog.cpp \
    src/ui/view/TestCaseView.cpp \
    src/ui/widget/ContactStateWidget.cpp \
    src/ui/widget/DataStreamPanel.cpp \
    src/ui/widget/GlassPanel.cpp \
    src/ui/widget/PaginationBar.cpp \
    src/ui/widget/RelayDiagramWidget.cpp \
    src/ui/widget/RelayWorkstationCard.cpp \
    src/ui/widget/ResultListPanel.cpp \
    src/ui/widget/StandardCompareWidget.cpp \
    src/ui/widget/StepFlowPanel.cpp \
    src/ui/widget/VoltageChartWidget.cpp \
    src/util/Crc16.cpp \
    src/util/Logger.cpp \
    src/util/SettingMeta.cpp \
    src/util/Settings.cpp \
    src/util/ThemeManager.cpp \
    src/util/WindowChrome.cpp

HEADERS += \
    src/app/Application.h \
    src/comm/DeviceConnectionService.h \
    src/comm/LinkBase.h \
    src/comm/TcpLink.h \
    src/model/Measurement.h \
    src/model/RelayTemplate.h \
    src/model/RelayTestProfile.h \
    src/model/TemplateCaseMetricSelection.h \
    src/model/TemplateItem.h \
    src/model/TemplateItemConfig.h \
    src/model/TestCase.h \
    src/model/TestPlan.h \
    src/model/TestSession.h \
    src/model/User.h \
    src/persist/Database.h \
    src/persist/Schema.h \
    src/persist/Repository/ResultRepo.h \
    src/persist/Repository/SessionRepo.h \
    src/persist/Repository/SystemConfigAuditRepo.h \
    src/persist/Repository/SystemConfigRepo.h \
    src/persist/Repository/TemplateRepo.h \
    src/persist/Repository/TestCaseRepo.h \
    src/persist/Repository/UserRepo.h \
    src/protocol/BacpHeartbeatCodec.h \
    src/service/AuthService.h \
    src/service/HistoryService.h \
    src/service/RelayTestProfileService.h \
    src/service/ReportService.h \
    src/service/TemplateService.h \
    src/service/TestCaseService.h \
    src/service/TestCaseXmlCodec.h \
    src/ui/MainWindow.h \
    src/ui/Theme.h \
    src/ui/view/CreateTaskDialog.h \
    src/ui/view/HistoryView.h \
    src/ui/view/LoginDialog.h \
    src/ui/view/SessionDetailDialog.h \
    src/ui/view/SettingsView.h \
    src/ui/view/TaskExecuteView.h \
    src/ui/view/TemplateEditDialog.h \
    src/ui/view/TemplateView.h \
    src/ui/view/TestCaseEditDialog.h \
    src/ui/view/TestCaseView.h \
    src/ui/widget/ContactStateWidget.h \
    src/ui/widget/DataStreamPanel.h \
    src/ui/widget/GlassPanel.h \
    src/ui/widget/PaginationBar.h \
    src/ui/widget/RelayDiagramWidget.h \
    src/ui/widget/RelayWorkstationCard.h \
    src/ui/widget/ResultListPanel.h \
    src/ui/widget/StandardCompareWidget.h \
    src/ui/widget/StepFlowPanel.h \
    src/ui/widget/VoltageChartWidget.h \
    src/util/Crc16.h \
    src/util/Logger.h \
    src/util/SettingMeta.h \
    src/util/Settings.h \
    src/util/ThemeManager.h \
    src/util/WindowChrome.h

# 资源
RESOURCES += resource/relay.qrc

# 翻译文件
TRANSLATIONS += translations/relay_zh_CN.ts \
                translations/relay_en.ts

# Windows 图标与元信息
win32 {
    # app.ico 同时作为 exe 内嵌图标（RC_ICONS）和运行时静态文件（由打包脚本复制）
    # 替换图标只需覆盖 resource/icons/app.ico 后重新打包
    RC_ICONS = $$_PRO_FILE_PWD_/resource/icons/app.ico
    QMAKE_TARGET_DESCRIPTION = "继电器智能校验装置上位机"
    QMAKE_TARGET_COMPANY = "YourCompany"
    QMAKE_TARGET_PRODUCT = "RelayTesterHost"
    # WindowChrome::applyDarkTitleBar 使用 DWM API
    LIBS += -ldwmapi
}

# Linux：编译时写入 RPATH=$ORIGIN/lib，运行时优先从 lib/ 加载 Qt .so
# Ubuntu 便携打包脚本会把 Qt 库复制到 lib/
linux {
    QMAKE_LFLAGS += -Wl,-rpath,\'\$$ORIGIN/lib\'
}

# 统一输出目录：build/{Qt版本}/debug|release
# 默认输出到项目内 build/；Docker/Shadow Build 可通过 BUILD_ROOT 覆盖
CONFIG(debug, debug|release) {
    BUILD_MODE = debug
} else {
    BUILD_MODE = release
}
isEmpty(BUILD_ROOT) {
    BUILD_ROOT = $$_PRO_FILE_PWD_/build/$$QT_VERSION/$$BUILD_MODE
} else {
    BUILD_ROOT = $$clean_path($$BUILD_ROOT)
}
DESTDIR     = $$BUILD_ROOT
OBJECTS_DIR = $$BUILD_ROOT/.obj
MOC_DIR     = $$BUILD_ROOT/.moc
RCC_DIR     = $$BUILD_ROOT/.rcc
UI_DIR      = $$BUILD_ROOT/.ui

# 发布模式额外优化
CONFIG(release, debug|release) {
    DEFINES += QT_NO_DEBUG_OUTPUT
    QMAKE_CXXFLAGS_RELEASE += -O2
}

# 调试模式
CONFIG(debug, debug|release) {
    DEFINES += QT_DEBUG
}
