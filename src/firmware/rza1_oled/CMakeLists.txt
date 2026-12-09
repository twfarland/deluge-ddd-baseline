# SPDX-License-Identifier: GPL-3.0-or-later
# Standalone Shift-Bootable RZ/A1L OLED Firmware Target for the DDD Core-First Deluge Fork.
#
# Links ONLY:
#   - Layers 1-4 DDD libraries (deluge_core, deluge_audio, deluge_adapter_*)
#   - Minimal Renesas RZ/A1L peripheral BSP + FatFs (no legacy ModelStack/Song/Sound/GUI)
#   - Deluge Shift-boot vector table (start.S with ".BootLoad_ValidProgramTest.")

cmake_minimum_required(VERSION 3.22)
project(deluge_ddd_rza1_oled LANGUAGES C CXX ASM)

set(CMAKE_C_STANDARD 23)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(REPO_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../..")

# Pull in the 7 pure DDD libraries (Layers 1-4)
add_subdirectory("${REPO_ROOT}/src/core" "${CMAKE_CURRENT_BINARY_DIR}/ddd_core")
add_subdirectory("${REPO_ROOT}/src/audio" "${CMAKE_CURRENT_BINARY_DIR}/ddd_audio")
add_subdirectory("${REPO_ROOT}/src/adapters/persistence" "${CMAKE_CURRENT_BINARY_DIR}/ddd_persistence")
add_subdirectory("${REPO_ROOT}/src/adapters/io" "${CMAKE_CURRENT_BINARY_DIR}/ddd_io")
add_subdirectory("${REPO_ROOT}/src/adapters/ui" "${CMAKE_CURRENT_BINARY_DIR}/ddd_ui")
add_subdirectory("${REPO_ROOT}/src/adapters/media" "${CMAKE_CURRENT_BINARY_DIR}/ddd_media")
add_subdirectory("${REPO_ROOT}/src/adapters/platform" "${CMAKE_CURRENT_BINARY_DIR}/ddd_platform")

# Minimal Renesas RZ/A1L + FatFs + Deluge low-level peripheral BSP (zero legacy Song/Sound/ModelStack)
set(RZA1_BSP_SOURCES
    "${REPO_ROOT}/src/RZA1/compiler/asm/start.S"
    "${REPO_ROOT}/src/RZA1/compiler/asm/access.S"
    "${REPO_ROOT}/src/RZA1/compiler/asm/initsct.S"
    "${REPO_ROOT}/src/RZA1/compiler/asm/reset_handler.S"
    "${REPO_ROOT}/src/RZA1/compiler/asm/ttb_init.S"
    "${REPO_ROOT}/src/RZA1/compiler/asm/irqfiq_handler.S"
    "${REPO_ROOT}/src/RZA1/compiler/asm/isr.S"
    "${REPO_ROOT}/src/RZA1/compiler/asm/l1_cache_init.S"
    "${REPO_ROOT}/src/RZA1/compiler/asm/l1_cache_operation.s"
    "${REPO_ROOT}/src/RZA1/bsc/bsc_userdef.c"
    "${REPO_ROOT}/src/RZA1/cache/cache.c"
    "${REPO_ROOT}/src/RZA1/gpio/gpio.c"
    "${REPO_ROOT}/src/RZA1/intc/intc.c"
    "${REPO_ROOT}/src/RZA1/intc/intc_handler.c"
    "${REPO_ROOT}/src/RZA1/intc/intc_userdef.c"
    "${REPO_ROOT}/src/RZA1/mtu/mtu.c"
    "${REPO_ROOT}/src/RZA1/oled/oled_low_level.c"
    "${REPO_ROOT}/src/RZA1/ostm/ostm.c"
    "${REPO_ROOT}/src/RZA1/rspi/rspi.c"
    "${REPO_ROOT}/src/RZA1/ssi/ssi.c"
    "${REPO_ROOT}/src/RZA1/stb/stb.c"
    "${REPO_ROOT}/src/RZA1/system/rza_io_regrw.c"
    "${REPO_ROOT}/src/RZA1/uart/sio_char.c"
    "${REPO_ROOT}/src/RZA1/diskio.c"
    "${REPO_ROOT}/src/RZA1/peripheral_init_basic.c"
    "${REPO_ROOT}/src/RZA1/sdhi/src/sd/access/sd_cd.c"
    "${REPO_ROOT}/src/RZA1/sdhi/src/sd/access/sd_cmd.c"
    "${REPO_ROOT}/src/RZA1/sdhi/src/sd/access/sd_format.c"
    "${REPO_ROOT}/src/RZA1/sdhi/src/sd/access/sd_init.c"
    "${REPO_ROOT}/src/RZA1/sdhi/src/sd/access/sd_int.c"
    "${REPO_ROOT}/src/RZA1/sdhi/src/sd/access/sd_mount.c"
    "${REPO_ROOT}/src/RZA1/sdhi/src/sd/access/sd_read.c"
    "${REPO_ROOT}/src/RZA1/sdhi/src/sd/access/sd_trns.c"
    "${REPO_ROOT}/src/RZA1/sdhi/src/sd/access/sd_upcase_table.c"
    "${REPO_ROOT}/src/RZA1/sdhi/src/sd/access/sd_util.c"
    "${REPO_ROOT}/src/RZA1/sdhi/src/sd/access/sd_write.c"
    "${REPO_ROOT}/src/RZA1/sdhi/src/sd/sdio/sdio_direct.c"
    "${REPO_ROOT}/src/RZA1/sdhi/src/sd/sdio/sdio_int.c"
    "${REPO_ROOT}/src/RZA1/sdhi/src/sd/sdio/sdio_read.c"
    "${REPO_ROOT}/src/RZA1/sdhi/src/sd/sdio/sdio_trns.c"
    "${REPO_ROOT}/src/RZA1/sdhi/src/sd/sdio/sdio_util.c"
    "${REPO_ROOT}/src/RZA1/sdhi/src/sd/sdio/sdio_write.c"
    "${REPO_ROOT}/src/RZA1/sdhi/userdef/sd_dev_dmacdrv.c"
    "${REPO_ROOT}/src/RZA1/sdhi/userdef/sd_dev_low.c"
    "${REPO_ROOT}/src/deluge/drivers/cache/invalidate.S"
    "${REPO_ROOT}/src/deluge/drivers/dmac/dmac.c"
    "${REPO_ROOT}/src/deluge/drivers/oled/oled.c"
    "${REPO_ROOT}/src/deluge/drivers/rspi/rspi.c"
    "${REPO_ROOT}/src/deluge/drivers/sd/sd.c"
    "${REPO_ROOT}/src/deluge/drivers/ssi/ssi.c"
    "${REPO_ROOT}/src/deluge/drivers/uart/uart.c"
    "${REPO_ROOT}/src/OSLikeStuff/timers_interrupts/timers_interrupts.c"
    "${REPO_ROOT}/src/fatfs/ff.c"
    "${REPO_ROOT}/src/fatfs/ffsystem.c"
    "${REPO_ROOT}/src/fatfs/ffunicode.c"
)

set_source_files_properties(
    "${REPO_ROOT}/src/RZA1/compiler/asm/l1_cache_operation.s"
    PROPERTIES LANGUAGE ASM
)

add_library(rza1_minimal_bsp STATIC ${RZA1_BSP_SOURCES})
target_include_directories(rza1_minimal_bsp PUBLIC
    "${REPO_ROOT}/src"
    "${REPO_ROOT}/src/deluge"
    "${REPO_ROOT}/src/fatfs"
    "${REPO_ROOT}/src/OSLikeStuff"
    "${REPO_ROOT}/src/RZA1/sdhi/inc"
    "${REPO_ROOT}/src/RZA1/sdhi/src/sd/inc"
)
target_compile_definitions(rza1_minimal_bsp PUBLIC
    HAVE_OLED=1
    HAVE_RTT=0
    ENABLE_TEXT_OUTPUT=0
)
target_compile_options(rza1_minimal_bsp PRIVATE
    -Os
    -ffunction-sections
    -fdata-sections
    -fsigned-char
    -Wno-unused-variable
    -Wno-unused-but-set-variable
    -Wno-unused-parameter
    -Wno-incompatible-pointer-types
    -Wno-discarded-qualifiers
    -Wno-implicit-function-declaration
    -Wno-pointer-sign
    -Wno-int-conversion
    $<$<COMPILE_LANGUAGE:ASM>:-x;assembler-with-cpp>
)

add_executable(deluge-ddd-oled.elf
    rza1_ddd_resetprg.c
    rza1_bsp_shims.c
    fatfs_sandbox_storage.cpp
    rza1_board_init.cpp
    rza1_hardware_io.cpp
    rza1_oled_main.cpp
)

target_link_libraries(deluge-ddd-oled.elf PRIVATE
    rza1_minimal_bsp
    deluge_platform
    deluge_ui_adapter
    deluge_media_adapter
    deluge_io_adapters
    deluge_persistence
    deluge_audio
    deluge_core
)

target_compile_options(deluge-ddd-oled.elf PRIVATE
    -Os
    -ffunction-sections
    -fdata-sections
    $<$<COMPILE_LANGUAGE:CXX>:-fno-exceptions;-fno-rtti;-fno-threadsafe-statics;-fno-use-cxa-atexit>
)

target_link_options(deluge-ddd-oled.elf PRIVATE
    -T "${CMAKE_CURRENT_SOURCE_DIR}/rza1_ddd_oled.ld"
    -nostartfiles
    -Wl,--entry=start
    -Wl,--gc-sections
    -Wl,-Map=${CMAKE_CURRENT_BINARY_DIR}/deluge-ddd-oled.map
    -Wl,--print-memory-usage
)

add_custom_command(TARGET deluge-ddd-oled.elf POST_BUILD
    COMMAND ${CMAKE_OBJCOPY} -O binary -S $<TARGET_FILE:deluge-ddd-oled.elf>
            "${CMAKE_CURRENT_BINARY_DIR}/deluge-ddd-oled.bin"
    COMMENT "Generating Shift-bootable RZ/A1L OLED firmware image deluge-ddd-oled.bin"
)
