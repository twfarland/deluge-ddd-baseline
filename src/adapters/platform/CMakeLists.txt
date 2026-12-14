# SPDX-License-Identifier: GPL-3.0-or-later
cmake_minimum_required(VERSION 3.24)
project(DelugePlatformAdapter LANGUAGES CXX)

add_library(deluge_platform STATIC sd_safety.cpp song_hydrator_fx.cpp song_hydrator.cpp project_editor.cpp live_automation_arranger.cpp global_settings.cpp resample_recorder.cpp platform_shell.cpp platform_shell_live.cpp)
target_include_directories(deluge_platform PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(deluge_platform PUBLIC
    deluge_core
    deluge_audio
    deluge_persistence
    deluge_io_adapters
    deluge_ui_adapter
    deluge_media_adapter)
target_compile_features(deluge_platform PUBLIC cxx_std_23)
set_target_properties(deluge_platform PROPERTIES CXX_EXTENSIONS OFF)
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(deluge_platform PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Werror)
endif()
