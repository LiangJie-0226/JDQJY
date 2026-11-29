# Same product integration harness, linking the actual PowerSupplyService in simulation mode.
include(board_simulator_test.pro)
TARGET = board_real_power_test
DEFINES += BOARD_SIM_REAL_POWER
SOURCES += ../../src/service/PowerSupplyService.cpp
DESTDIR = $$clean_path($$PWD/../../build/6.10.2/power-simulation-qa)
OBJECTS_DIR = $$DESTDIR/.obj-integration
MOC_DIR = $$DESTDIR/.moc-integration
RCC_DIR = $$DESTDIR/.rcc-integration
