#-------------------------------------------------
# 16路ADC通道波形校准工具（从主程序QtJDQJY裁剪而来）
# 只保留：TCP服务接入 + wsrtt v3.0风格波形编解码 + 波形绘制界面
#-------------------------------------------------
QT       += core gui widgets network charts
CONFIG   += c++17 utf8

TARGET    = QtJDQJYATOOL
TEMPLATE  = app

SOURCES += \
    src/main.cpp \
    src/protocol/WaveformCodec.cpp \
    src/comm/ToolServer.cpp \
    src/service/WaveformService.cpp \
    src/ui/MainWindow.cpp

HEADERS += \
    src/protocol/WaveformCodec.h \
    src/comm/ToolServer.h \
    src/service/WaveformService.h \
    src/ui/MainWindow.h
