# SPDX-License-Identifier: GPL-3.0-or-later
cmake_minimum_required(VERSION 3.24)
project(DelugePersistenceAdapter LANGUAGES CXX)

add_library(deluge_persistence STATIC mini_xml_parser.cpp official_xml_patch_parser.cpp official_xml_song_meta.cpp official_xml_importer.cpp official_xml_exporter.cpp)
target_include_directories(deluge_persistence PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(deluge_persistence PUBLIC deluge_core)
target_compile_features(deluge_persistence PUBLIC cxx_std_23)
set_target_properties(deluge_persistence PROPERTIES CXX_EXTENSIONS OFF)
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(deluge_persistence PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Werror)
endif()
