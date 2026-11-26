QT += core testlib
CONFIG += console testcase
CONFIG -= app_bundle
TEMPLATE = app
TARGET = tst_statistics
INCLUDEPATH += ../../src
SOURCES += tst_statistics.cpp
HEADERS += ../../src/engine/StatisticsEngine.h ../../src/engine/TrendStore.h ../../src/engine/RingBuffer.h
