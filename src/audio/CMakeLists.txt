# SPDX-License-Identifier: GPL-3.0-or-later
cmake_minimum_required(VERSION 3.24)
project(DelugeAudioInterfaces LANGUAGES CXX)

add_library(deluge_audio STATIC patch.cpp official_dsp_kernels.cpp official_voice_engine.cpp subtractive_engine.cpp fm_wavetable_engine.cpp fx_units.cpp fx_mixer.cpp sample_looper_engine.cpp)
target_include_directories(deluge_audio PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(deluge_audio PUBLIC deluge_core)
target_compile_features(deluge_audio PUBLIC cxx_std_23)
set_target_properties(deluge_audio PROPERTIES CXX_EXTENSIONS OFF)
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(deluge_audio PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Werror)
endif()
