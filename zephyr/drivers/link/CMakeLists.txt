# SPDX-License-Identifier: Apache-2.0
zephyr_library()
zephyr_library_sources(w1_link.c ${ZEPHYR_WATCH1_MODULE_DIR}/common/w1link/w1link.c)
