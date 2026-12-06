# SPDX-License-Identifier: Apache-2.0
cmake_minimum_required(VERSION 3.20.0)
find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(w1_clock)
target_sources(app PRIVATE src/main.c src/w1_font_clock_96.c src/art.c src/games.c
               ../../../common/w1assets/w1_assets.c)
target_include_directories(app PRIVATE ../../../common/w1assets)
