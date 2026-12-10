# Desk Companion – ESP32-P4-Display. Bauen:
#   idf.py build                                  (ESP32-P4 ab Revision 3.0, neue Boards)
#   idf.py -B build-rev1 -DP4_REV=1 build         (ESP32-P4 Revision 1.x, ältere Boards)
cmake_minimum_required(VERSION 3.22)

if(NOT DEFINED P4_REV)
    set(P4_REV 3)
endif()
set(SDKCONFIG_DEFAULTS "${CMAKE_CURRENT_LIST_DIR}/sdkconfig.defaults;${CMAKE_CURRENT_LIST_DIR}/sdkconfig.defaults.rev${P4_REV}")
set(SDKCONFIG "${CMAKE_BINARY_DIR}/sdkconfig")

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(desk_companion_display)
