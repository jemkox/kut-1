# Copyright (c) 2026 jemko
# SPDX-License-Identifier: Apache-2.0
set(SOC_LINKER_SCRIPT ${ZEPHYR_BASE}/include/zephyr/arch/riscv/common/linker.ld CACHE INTERNAL "")
zephyr_sources(soc.c)
# include/w1: custom_isa.h (Xw1game), tcm.h (ITCM / DTCM placement)
zephyr_include_directories(${CMAKE_CURRENT_LIST_DIR}/../../../../include)
