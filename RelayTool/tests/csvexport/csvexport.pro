QT += core testlib
CONFIG += console testcase
CONFIG -= app_bundle
TEMPLATE = app
TARGET = tst_csvexport
INCLUDEPATH += ../../src
SOURCES += tst_csvexport.cpp ../../src/engine/CsvExporter.cpp
HEADERS += ../../src/engine/CsvExporter.h ../../src/engine/RingBuffer.h
