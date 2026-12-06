# SPDX-License-Identifier: Apache-2.0
add_subdirectory_ifdef(CONFIG_W1_GFX gfx)
add_subdirectory_ifdef(CONFIG_W1_FBQ display)
add_subdirectory_ifdef(CONFIG_W1_LINK link)
add_subdirectory_ifdef(CONFIG_W1_SPINAND flash)
