# SPDX-License-Identifier: Apache-2.0
# Watch 1 ESP32-S3 firmware (Zephyr, contract §1: Zephyr on both processors).
#   west build -b esp32s3_devkitc/esp32s3/procpu esp32
# (the devkit until the watch board has a board definition; pins in
# boards/esp32s3_devkitc_esp32s3_procpu.overlay)
cmake_minimum_required(VERSION 3.20.0)
find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(w1_esp)
target_include_directories(app PRIVATE w1esp/include ../common/w1link ../common/w1assets ../common/w1save)
target_sources(app PRIVATE src/main.c src/hal.c src/phone.c src/haptics.c src/charger.c src/crown.c src/sensors.c src/heat.c src/audio.c w1esp/w1_esp.c w1esp/w1_touch.c
               w1esp/w1_gb.c w1esp/w1_haptic.c w1esp/w1_charger.c w1esp/w1_crown.c w1esp/w1_imu.c w1esp/w1_compass.c w1esp/w1_magcal.c w1esp/w1_heat.c w1esp/w1_gauge.c
               w1esp/w1_ppg.c w1esp/w1_temp.c w1esp/w1_audio.c w1esp/w1_gowin.c w1esp/w1_console.c w1esp/w1_imgw.c
               ../common/w1link/w1link.c ../common/w1assets/w1_assets.c ../common/w1save/w1save.c)
# the sandbox's game (src/devkit_game.c): the Dock's FPGA over JTAG
target_sources_ifdef(CONFIG_W1_DEVKIT_GAME app PRIVATE src/devkit_game.c w1esp/w1_gowin_jtag.c)
target_sources_ifdef(CONFIG_W1_LIGHT_SLEEP app PRIVATE src/sleep.c)
# Lite mode: the panel driver, the face, and the clock's 96 px digits
target_sources_ifdef(CONFIG_W1_LITE app PRIVATE src/amoled_disp.c src/amoled_probe.c src/lite.c src/kut_logo.c
                     w1esp/w1_amoled.c ../zephyr/apps/w1_clock/src/w1_font_clock_96.c)

# voice commands (src/voice.c): the network of common/w1kws with the trained
# model built in, as C made from bench/ai/model22 by tools/kws_c_model.py
set(W1_KWS_MODEL ${CMAKE_CURRENT_SOURCE_DIR}/../bench/ai/model22)
add_custom_command(OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/w1_kws_model.c
  COMMAND ${PYTHON_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/../tools/kws_c_model.py
          ${W1_KWS_MODEL}/kws_model.bin ${CMAKE_CURRENT_BINARY_DIR}/w1_kws_model.c w1_kws_model
          --clips ${W1_KWS_MODEL}/clips.bin
  DEPENDS ${W1_KWS_MODEL}/kws_model.bin ${W1_KWS_MODEL}/clips.bin
          ${CMAKE_CURRENT_SOURCE_DIR}/../tools/kws_c_model.py
  VERBATIM)
target_include_directories(app PRIVATE ../common/w1kws)
target_sources(app PRIVATE src/voice.c src/mic.c w1esp/w1_voice.c ../common/w1kws/w1_kws.c
               ${CMAKE_CURRENT_BINARY_DIR}/w1_kws_model.c)
