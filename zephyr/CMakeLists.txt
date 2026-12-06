# SPDX-License-Identifier: Apache-2.0
# Watch 1 drivers (module.yml: cmake: zephyr)
zephyr_include_directories(include ${ZEPHYR_WATCH1_MODULE_DIR}/common/w1link)
add_subdirectory(drivers)
