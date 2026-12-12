# SPDX-License-Identifier: GPL-3.0-or-later
cmake_minimum_required(VERSION 3.24)
project(DelugeUiAdapter LANGUAGES CXX)

add_library(deluge_ui_adapter STATIC semantic_ui.cpp semantic_ui_flows.cpp oled_framebuffer.cpp pad_grid_renderer.cpp oled_menu_tree.cpp deluge_ui_controller.cpp preset_browser.cpp button_led_matrix.cpp)
target_include_directories(deluge_ui_adapter PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(deluge_ui_adapter PUBLIC deluge_core)
target_compile_features(deluge_ui_adapter PUBLIC cxx_std_23)
set_target_properties(deluge_ui_adapter PROPERTIES CXX_EXTENSIONS OFF)
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(deluge_ui_adapter PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Werror)
endif()
