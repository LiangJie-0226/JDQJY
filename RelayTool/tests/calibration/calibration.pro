QT += core testlib
CONFIG += console testcase
CONFIG -= app_bundle
TEMPLATE = app
TARGET = tst_calibration
INCLUDEPATH += ../../src
SOURCES += tst_calibration.cpp ../../src/ChannelCalibration.cpp
HEADERS += ../../src/ChannelCalibration.h
