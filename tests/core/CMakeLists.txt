# SPDX-License-Identifier: GPL-3.0-or-later
cmake_minimum_required(VERSION 3.24)
project(DelugeCoreTests LANGUAGES C CXX)
enable_testing()

include(FetchContent)
FetchContent_Declare(
    cpputest
    GIT_REPOSITORY https://github.com/cpputest/cpputest.git
    GIT_TAG eccbc2190c672e598c1dd2bf5e4295f5ba27aad1
)
set(TESTS OFF CACHE BOOL "Disable CppUTest self-tests" FORCE)
set(CPPUTEST_MEM_LEAK_DETECTION_DISABLED ON CACHE BOOL "Avoid macro replacement of C++ standard headers" FORCE)
FetchContent_MakeAvailable(cpputest)

add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../../src/core" core)
add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../../src/audio" audio)
add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../../src/adapters/persistence" persistence)
add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../../src/adapters/dsp" dsp_adapter)
add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../../src/adapters/io" io_adapters)
add_executable(CoreTests composition_test.cpp editing_test.cpp performance_test.cpp condition_test.cpp cross_screen_test.cpp publication_test.cpp bounded_test.cpp handoff_test.cpp reposition_test.cpp resume_test.cpp codec_test.cpp sample_clock_test.cpp render_test.cpp render_dense_test.cpp rt_step_test.cpp project_test.cpp persistence_test.cpp dsp_test.cpp musical_tools_test.cpp arranger_io_test.cpp)
target_compile_features(CoreTests PRIVATE cxx_std_23)
set_target_properties(CoreTests PROPERTIES CXX_EXTENSIONS OFF)
target_compile_definitions(CoreTests PRIVATE DELUGE_FIXTURES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../fixtures/official_4x")
target_link_libraries(CoreTests PRIVATE deluge_core deluge_audio deluge_persistence deluge_dsp_adapter deluge_io_adapters CppUTest)
add_test(NAME CoreTests COMMAND CoreTests -v)

add_executable(CoreEditPlay edit_play.cpp)
target_compile_features(CoreEditPlay PRIVATE cxx_std_23)
set_target_properties(CoreEditPlay PROPERTIES CXX_EXTENSIONS OFF)
target_link_libraries(CoreEditPlay PRIVATE deluge_core)
add_test(NAME CoreEditPlay COMMAND CoreEditPlay)

add_executable(CoreLiveEditPlay live_edit_play.cpp)
target_compile_features(CoreLiveEditPlay PRIVATE cxx_std_23)
set_target_properties(CoreLiveEditPlay PROPERTIES CXX_EXTENSIONS OFF)
target_link_libraries(CoreLiveEditPlay PRIVATE deluge_core)
add_test(NAME CoreLiveEditPlay COMMAND CoreLiveEditPlay)

add_executable(CoreBoundedPlay bounded_play.cpp)
target_compile_features(CoreBoundedPlay PRIVATE cxx_std_23)
set_target_properties(CoreBoundedPlay PROPERTIES CXX_EXTENSIONS OFF)
target_link_libraries(CoreBoundedPlay PRIVATE deluge_core)
add_test(NAME CoreBoundedPlay COMMAND CoreBoundedPlay)

add_executable(CoreHandoffPlay handoff_play.cpp)
target_compile_features(CoreHandoffPlay PRIVATE cxx_std_23)
set_target_properties(CoreHandoffPlay PROPERTIES CXX_EXTENSIONS OFF)
target_link_libraries(CoreHandoffPlay PRIVATE deluge_core)
add_test(NAME CoreHandoffPlay COMMAND CoreHandoffPlay)

# Fault replacements are linked only into this isolated host executable.
add_executable(CoreAllocationTests allocation_test.cpp allocation_observer.cpp reposition_allocation_test.cpp resume_allocation_test.cpp codec_allocation_test.cpp sample_clock_allocation_test.cpp render_allocation_test.cpp rt_allocation_test.cpp project_allocation_test.cpp dsp_allocation_test.cpp)
target_compile_features(CoreAllocationTests PRIVATE cxx_std_23)
set_target_properties(CoreAllocationTests PROPERTIES CXX_EXTENSIONS OFF)
target_link_libraries(CoreAllocationTests PRIVATE deluge_core deluge_audio deluge_dsp_adapter CppUTest)
add_test(NAME CoreAllocationTests COMMAND CoreAllocationTests -v)

add_executable(CoreRepositionPlay reposition_play.cpp)
target_compile_features(CoreRepositionPlay PRIVATE cxx_std_23)
set_target_properties(CoreRepositionPlay PROPERTIES CXX_EXTENSIONS OFF)
target_link_libraries(CoreRepositionPlay PRIVATE deluge_core)
add_test(NAME CoreRepositionPlay COMMAND CoreRepositionPlay)

add_executable(CoreResumePlay resume_play.cpp)
target_compile_features(CoreResumePlay PRIVATE cxx_std_23)
set_target_properties(CoreResumePlay PROPERTIES CXX_EXTENSIONS OFF)
target_link_libraries(CoreResumePlay PRIVATE deluge_core)
add_test(NAME CoreResumePlay COMMAND CoreResumePlay)

add_executable(CoreCodecPlay codec_play.cpp)
target_compile_features(CoreCodecPlay PRIVATE cxx_std_23)
set_target_properties(CoreCodecPlay PROPERTIES CXX_EXTENSIONS OFF)
target_link_libraries(CoreCodecPlay PRIVATE deluge_core)
add_test(NAME CoreCodecPlay COMMAND CoreCodecPlay)

add_executable(CoreSampleClockPlay sample_clock_play.cpp)
target_compile_features(CoreSampleClockPlay PRIVATE cxx_std_23)
set_target_properties(CoreSampleClockPlay PROPERTIES CXX_EXTENSIONS OFF)
target_link_libraries(CoreSampleClockPlay PRIVATE deluge_core)
add_test(NAME CoreSampleClockPlay COMMAND CoreSampleClockPlay)

add_executable(CoreRenderPlay render_play.cpp)
target_compile_features(CoreRenderPlay PRIVATE cxx_std_23)
set_target_properties(CoreRenderPlay PROPERTIES CXX_EXTENSIONS OFF)
target_link_libraries(CoreRenderPlay PRIVATE deluge_core)
add_test(NAME CoreRenderPlay COMMAND CoreRenderPlay)

add_executable(CoreRtPlay rt_play.cpp)
target_compile_features(CoreRtPlay PRIVATE cxx_std_23)
set_target_properties(CoreRtPlay PROPERTIES CXX_EXTENSIONS OFF)
target_link_libraries(CoreRtPlay PRIVATE deluge_core)
add_test(NAME CoreRtPlay COMMAND CoreRtPlay)

add_executable(CoreProjectPlay project_play.cpp)
target_compile_features(CoreProjectPlay PRIVATE cxx_std_23)
set_target_properties(CoreProjectPlay PROPERTIES CXX_EXTENSIONS OFF)
target_link_libraries(CoreProjectPlay PRIVATE deluge_core)
add_test(NAME CoreProjectPlay COMMAND CoreProjectPlay)

add_executable(CorePersistencePlay persistence_play.cpp)
target_compile_features(CorePersistencePlay PRIVATE cxx_std_23)
set_target_properties(CorePersistencePlay PROPERTIES CXX_EXTENSIONS OFF)
target_compile_definitions(CorePersistencePlay PRIVATE DELUGE_FIXTURES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../fixtures/official_4x")
target_link_libraries(CorePersistencePlay PRIVATE deluge_core deluge_persistence)
add_test(NAME CorePersistencePlay COMMAND CorePersistencePlay)

add_executable(CoreDspPlay dsp_play.cpp)
target_compile_features(CoreDspPlay PRIVATE cxx_std_23)
set_target_properties(CoreDspPlay PROPERTIES CXX_EXTENSIONS OFF)
target_compile_definitions(CoreDspPlay PRIVATE DELUGE_FIXTURES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../fixtures/official_4x")
target_link_libraries(CoreDspPlay PRIVATE deluge_core deluge_audio deluge_persistence deluge_dsp_adapter)
add_test(NAME CoreDspPlay COMMAND CoreDspPlay)
