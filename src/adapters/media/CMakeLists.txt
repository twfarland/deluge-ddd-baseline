# SPDX-License-Identifier: GPL-3.0-or-later
cmake_minimum_required(VERSION 3.24)
project(DelugeMediaAdapter LANGUAGES CXX)

add_library(deluge_media_adapter STATIC cluster_sample_cache.cpp wav_codec.cpp)
target_include_directories(deluge_media_adapter PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(deluge_media_adapter PUBLIC deluge_core)
target_compile_features(deluge_media_adapter PUBLIC cxx_std_23)
set_target_properties(deluge_media_adapter PROPERTIES CXX_EXTENSIONS OFF)
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(deluge_media_adapter PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Werror)
endif()
