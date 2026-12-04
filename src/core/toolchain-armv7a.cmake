# SPDX-License-Identifier: GPL-3.0-or-later
# Reproducible ARMv7-A (Cortex-A9 / NEON, matching RZ/A1L) cross-compile toolchain
# for portable src/core and host-level QEMU user-mode verification.
set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR arm)

set(CMAKE_C_COMPILER arm-linux-gnueabihf-gcc-14)
set(CMAKE_CXX_COMPILER arm-linux-gnueabihf-g++-14)

set(DELUGE_ARMV7A_FLAGS "-mcpu=cortex-a9 -mfpu=neon -mfloat-abi=hard")
set(CMAKE_C_FLAGS_INIT "${DELUGE_ARMV7A_FLAGS}")
set(CMAKE_CXX_FLAGS_INIT "${DELUGE_ARMV7A_FLAGS}")

set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)
