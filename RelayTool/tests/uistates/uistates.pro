QT += core testlib concurrent network
CONFIG += console testcase c++17
TEMPLATE = app
TARGET = tst_uistates
INCLUDEPATH += ../../src ../../src/engine ../../Lib/JY5320/include
SOURCES += tst_uistates.cpp ../../src/engine/AcquisitionEngine.cpp
HEADERS += ../../src/engine/AcquisitionEngine.h
