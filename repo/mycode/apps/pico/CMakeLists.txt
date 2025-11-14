# SPDX-License-Identifier: Apache-2.0
cmake_minimum_required(VERSION 3.20.0)
list(APPEND ZEPHYR_EXTRA_MODULES
  ${CMAKE_CURRENT_LIST_DIR}/../../../modules/zephyr-cyw43-driver   # <-- adjust path
)
find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(pico)

set(BOARD boards/rpi_pico_w.overlay)

# Collect all required files for prac
FILE(GLOB app_sources src/*.c)
FILE(GLOB lib_sources ../../mylib/*.c)
target_sources(app PRIVATE ${app_sources} ${lib_sources})

target_sources(app PRIVATE src/main.c)

target_include_directories(app PRIVATE ../../include)


