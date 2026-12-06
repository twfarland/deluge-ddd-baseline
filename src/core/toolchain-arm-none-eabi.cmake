# SPDX-License-Identifier: GPL-3.0-or-later
# Bare-metal ARMv7-A (Cortex-A9 / NEON, RZ/A1L target) toolchain using arm-none-eabi GCC 14.2.
set(CMAKE_SYSTEM_NAME Generic)
set(CMAKE_SYSTEM_PROCESSOR arm)
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)

set(CMAKE_C_COMPILER arm-none-eabi-gcc)
set(CMAKE_CXX_COMPILER arm-none-eabi-g++)
set(CMAKE_ASM_COMPILER arm-none-eabi-gcc)
set(CMAKE_AR arm-none-eabi-ar CACHE FILEPATH "Archiver")
set(CMAKE_SIZE arm-none-eabi-size CACHE FILEPATH "Size")

set(DELUGE_BAREMETAL_FLAGS "-mcpu=cortex-a9 -mfpu=neon -mfloat-abi=hard -ffunction-sections -fdata-sections")
set(CMAKE_C_FLAGS_INIT "${DELUGE_BAREMETAL_FLAGS}")
set(CMAKE_CXX_FLAGS_INIT "${DELUGE_BAREMETAL_FLAGS}")
set(CMAKE_ASM_FLAGS_INIT "${DELUGE_BAREMETAL_FLAGS}")

set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)
