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

# 开发期递归引入所有源码（稳定后建议改为显式列举）
SOURCES += $$files(src/*.cpp, true) $$files(src/*.c, true)
HEADERS += $$files(src/*.h, true)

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
