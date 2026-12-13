# SPDX-License-Identifier: GPL-3.0-or-later
cmake_minimum_required(VERSION 3.24)
project(DelugeIoAdapters LANGUAGES CXX)

add_library(deluge_io_adapters STATIC midi_cv_adapters.cpp midi_input_adapter.cpp din_midi_stream.cpp midi_cc_clock_sync.cpp hw_telemetry.cpp)
target_include_directories(deluge_io_adapters PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(deluge_io_adapters PUBLIC deluge_core)
target_compile_features(deluge_io_adapters PUBLIC cxx_std_23)
set_target_properties(deluge_io_adapters PROPERTIES CXX_EXTENSIONS OFF)
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(deluge_io_adapters PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Werror)
endif()
