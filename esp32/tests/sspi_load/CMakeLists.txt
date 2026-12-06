# SPDX-License-Identifier: Apache-2.0
# sspi_load: the ESP32 writes a bitstream into the GW5A over SSPI (contract
# §8 step 5, D-4) on the sandbox: the Waveshare ESP32-S3-Touch-AMOLED-1.43
# wired to the Tang Primer 25K Dock's J7 (docs/watch1/BRINGUP.md, step 10).
# The sequence is the watch's own, esp32/w1esp/w1_gowin.c.
#   make esp32_sspi_load   (builds; west flash -d build/esp32_sspi)
cmake_minimum_required(VERSION 3.20.0)
find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(w1_sspi_load)
target_include_directories(app PRIVATE ../../w1esp/include)
target_sources(app PRIVATE src/main.c ../../w1esp/w1_gowin.c)
# the test bitstream, raw bytes (tools/fs2bin.py), kept in this chip's flash
if(NOT DEFINED W1_SSPI_BIN)
  set(W1_SSPI_BIN ${CMAKE_CURRENT_SOURCE_DIR}/../../../build/bringup/blink.bin)
endif()
if(DEFINED W1_SSPI_SUM)
  target_compile_definitions(app PRIVATE W1_SSPI_SUM=${W1_SSPI_SUM})
endif()
generate_inc_file_for_target(app ${W1_SSPI_BIN} ${ZEPHYR_BINARY_DIR}/include/generated/bitstream.inc)
