# SPDX-License-Identifier: GPL-3.0-or-later
cmake_minimum_required(VERSION 3.24)
project(DelugeCompositionCore LANGUAGES CXX)

add_library(deluge_core STATIC composition.cpp editing.cpp performance.cpp handoff.cpp codec.cpp sample_clock.cpp synthesis.cpp rt_step.cpp rt_render_step.cpp project.cpp project_scheduler.cpp musical_tools.cpp musical_feel.cpp arpeggiator.cpp arranger.cpp multiply.cpp parameter_scope.cpp recording.cpp project_codec.cpp)
target_include_directories(deluge_core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_compile_features(deluge_core PUBLIC cxx_std_23)
set_target_properties(deluge_core PROPERTIES CXX_EXTENSIONS OFF)
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(deluge_core PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Werror)
endif()
