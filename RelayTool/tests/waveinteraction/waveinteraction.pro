QT += core gui qml quick quickcontrols2 testlib concurrent network
CONFIG += console testcase c++17
TEMPLATE = app
TARGET = tst_waveinteraction
INCLUDEPATH += ../../src ../../src/engine ../../Lib/JY5320/include
SOURCES += tst_waveinteraction.cpp ../../src/WaveformView.cpp ../../src/ChannelCalibration.cpp ../../src/AlarmEngine.cpp ../../src/engine/CsvExporter.cpp
HEADERS += ../../src/WaveformView.h ../../src/ChannelCalibration.h ../../src/AlarmEngine.h
