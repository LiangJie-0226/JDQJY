QT += core gui qml quick quickcontrols2 concurrent testlib
CONFIG += console testcase c++17
TEMPLATE = app
TARGET = tst_soak
INCLUDEPATH += ../../src ../../src/engine ../../Lib/JY5320/include
SOURCES += tst_soak.cpp ../../src/DeviceController.cpp ../../src/engine/AcquisitionEngine.cpp ../../src/WaveformView.cpp ../../src/ChannelCalibration.cpp ../../src/AlarmEngine.cpp ../../src/engine/CsvExporter.cpp
HEADERS += ../../src/DeviceController.h ../../src/engine/AcquisitionEngine.h ../../src/WaveformView.h ../../src/ChannelCalibration.h ../../src/AlarmEngine.h
RESOURCES += ../../qml/qml.qrc
CONFIG += lrelease embed_translations
TRANSLATIONS += ../../translations/jy5323_en.ts

win32: LIBS += -lpsapi
