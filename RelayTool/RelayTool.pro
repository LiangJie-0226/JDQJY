QT += core gui qml quick quickcontrols2 concurrent network serialport
CONFIG += c++17
CONFIG -= app_bundle
# 单一Makefile模式：不为另一配置在-Debug根下生成debug/release目录（对象文件分置bin\debug、bin\release）
CONFIG -= debug_and_release
TEMPLATE = app
TARGET = RelayTool

# 目录结构：src/=C++源码与头文件，qml/=QML界面与资源，Lib/=第三方库（JY5320 SDK）
# 分层：src/engine/=无UI引擎（可单测），src/=设备/视图（engine/AcquisitionEngine 等见下）
SOURCES += src/main.cpp src/DeviceController.cpp src/engine/AcquisitionEngine.cpp src/WaveformView.cpp src/ChannelCalibration.cpp src/AlarmEngine.cpp            src/engine/CsvExporter.cpp
HEADERS += src/engine/StatisticsEngine.h src/engine/TrendStore.h src/engine/CsvExporter.h src/engine/RingBuffer.h src/engine/AcquisitionEngine.h             src/DeviceController.h src/WaveformView.h src/DataCollectConfig.h src/CsvRecorder.h src/NativeApi.h src/ChannelCalibration.h src/AlarmEngine.h src/BinRecorder.h
INCLUDEPATH += src $$PWD/src/engine
SOURCES += src/identity/BacpBoardIdentityCodec.cpp src/identity/BoardIdentityService.cpp
HEADERS += src/identity/BacpBoardIdentityCodec.h src/identity/BoardIdentityService.h
RESOURCES += qml/qml.qrc

# 第三方库随项目放在Lib/JY5320（自包含）；尚未放置时回退本机SDK安装目录，两种状态都可编译
exists($$PWD/Lib/JY5320/include/JY5320Core.h) {
    INCLUDEPATH += $$PWD/Lib/JY5320/include
} else {
    isEmpty(JY_SDK): JY_SDK = C:/SeeSharp/JYTEK/Hardware/DAQ/JY5320/driver/CPP
    INCLUDEPATH += $$JY_SDK/include
    message(Lib/JY5320缺失，回退本机SDK：$$JY_SDK/include（建议按Lib/README.md把SDK拷入Lib使项目自包含）)
}

# 唯一编译输出目录（Qt Creator 与 scripts/build.bat 一致）：exe/运行库/config.ini/csv 都在该bin下；
# 中间产物在bin\release、bin\debug（标准命名，按配置隔离），-Debug根目录不再有debug/release。
OUT_BIN = $$PWD/build/Desktop_Qt_6_10_2_MinGW_64_bit-Debug/bin
DESTDIR     = $$OUT_BIN
OBJECTS_DIR = $$OUT_BIN/release
MOC_DIR     = $$OUT_BIN/release
UI_DIR      = $$OUT_BIN/release
RCC_DIR     = $$OUT_BIN/release
CONFIG(debug, debug|release) {
    OBJECTS_DIR = $$OUT_BIN/debug
    MOC_DIR     = $$OUT_BIN/debug
    UI_DIR      = $$OUT_BIN/debug
    RCC_DIR     = $$OUT_BIN/debug
}

# Deploy configuration after linking for Qt Creator and command-line builds alike.
# Use forward-slash paths and shell_quote so both cmd and sh preserve Windows paths.
HEADERS += src/ConfigPaths.h
win32 {
    PRE_TARGETDEPS += $$PWD/data/config.ini $$PWD/scripts/build.ps1
    QMAKE_POST_LINK += powershell.exe -NoProfile -ExecutionPolicy Bypass -File $$shell_quote($$PWD/scripts/build.ps1) -DeployConfigOnly -OutputDirectory $$shell_quote($$OUT_BIN) -TemplateDirectory $$shell_quote($$PWD/data)
    # 厂商驱动DLL同样随链接部署到bin：Qt Creator直接构建（不走scripts/build.ps1打包）也能加载硬件SDK
    exists($$PWD/Lib/JY5320/bin/JY5320Core.dll) {
        PRE_TARGETDEPS += $$PWD/Lib/JY5320/bin/JY5320Core.dll
        QMAKE_POST_LINK += && $$QMAKE_COPY $$shell_quote($$shell_path($$PWD/Lib/JY5320/bin/JY5320Core.dll)) $$shell_quote($$shell_path($$OUT_BIN/JY5320Core.dll))
    }
}

win32: RC_ICONS = $$PWD/assets/app.ico

SOURCES += src/RuntimeDiagnostics.cpp
HEADERS += src/SafeApplication.h src/RuntimeDiagnostics.h

# Compile and embed translations so language switching works in every build.
CONFIG += lrelease embed_translations
TRANSLATIONS += translations/jy5323_en.ts

HEADERS += src/UiTranslation.h
