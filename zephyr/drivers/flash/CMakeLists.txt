# SPDX-License-Identifier: Apache-2.0
zephyr_library()
zephyr_library_sources(w1_spinand.c)
zephyr_library_sources_ifdef(CONFIG_W1_SAVE ${ZEPHYR_WATCH1_MODULE_DIR}/common/w1save/w1save.c)
zephyr_include_directories(${ZEPHYR_WATCH1_MODULE_DIR}/common/w1save)
