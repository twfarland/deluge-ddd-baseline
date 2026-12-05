# SPDX-License-Identifier: GPL-3.0-or-later
cmake_minimum_required(VERSION 3.24)
project(DelugeDspAdapter LANGUAGES CXX)

add_library(deluge_dsp_adapter STATIC legacy_voice_engine.cpp)
target_include_directories(deluge_dsp_adapter PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
# SYSTEM PRIVATE keeps legacy fixedpoint.h isolated to this adapter TU only.
target_include_directories(deluge_dsp_adapter SYSTEM PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/../../deluge")
target_link_libraries(deluge_dsp_adapter PUBLIC deluge_audio deluge_persistence)
target_compile_features(deluge_dsp_adapter PUBLIC cxx_std_23)
set_target_properties(deluge_dsp_adapter PROPERTIES CXX_EXTENSIONS OFF)
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(deluge_dsp_adapter PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Werror)
endif()
