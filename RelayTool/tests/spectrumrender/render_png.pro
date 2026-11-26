QT += core gui quick qml concurrent network
CONFIG += console
CONFIG -= app_bundle
TEMPLATE = app
TARGET = render_png
INCLUDEPATH += ../../src ../../src/engine ../../Lib/JY5320/include
SOURCES += render_png.cpp ../../src/WaveformView.cpp ../../src/ChannelCalibration.cpp ../../src/AlarmEngine.cpp ../../src/engine/CsvExporter.cpp
HEADERS += ../../src/WaveformView.h ../../src/ChannelCalibration.h ../../src/AlarmEngine.h
