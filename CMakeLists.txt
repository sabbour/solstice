cmake_minimum_required(VERSION 3.22)

project(Solstice VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if (NOT WIN32)
    message(FATAL_ERROR "Solstice supports Windows only.")
endif()

if (MSVC)
    add_compile_options(/W4 /permissive- /utf-8 /EHsc)
endif()

add_compile_definitions(UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)

include(FetchContent)

set(JUCE_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(JUCE_BUILD_EXTRAS OFF CACHE BOOL "" FORCE)

FetchContent_Declare(
    JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG 8.0.10
    GIT_SHALLOW TRUE
)

set(DOCTEST_WITH_TESTS OFF CACHE BOOL "" FORCE)
set(DOCTEST_NO_INSTALL ON CACHE BOOL "" FORCE)
FetchContent_Declare(
    doctest
    GIT_REPOSITORY https://github.com/doctest/doctest.git
    GIT_TAG v2.4.11
    GIT_SHALLOW TRUE
)

FetchContent_MakeAvailable(JUCE doctest)

# Compile JUCE modules once. Host and UI libraries expose this object library
# through their interface, so each final executable links the same JUCE objects.
add_library(solstice_juce_headers INTERFACE)
target_include_directories(solstice_juce_headers
    INTERFACE
        ${juce_SOURCE_DIR}/modules
        ${juce_SOURCE_DIR}/modules/juce_audio_processors/format_types/VST3_SDK
        ${juce_SOURCE_DIR}/modules/juce_audio_processors/format_types/LV2_SDK
        ${juce_SOURCE_DIR}/modules/juce_audio_processors/format_types/LV2_SDK/lv2
        ${juce_SOURCE_DIR}/modules/juce_audio_processors/format_types/LV2_SDK/serd
        ${juce_SOURCE_DIR}/modules/juce_audio_processors/format_types/LV2_SDK/sord
        ${juce_SOURCE_DIR}/modules/juce_audio_processors/format_types/LV2_SDK/sord/src
        ${juce_SOURCE_DIR}/modules/juce_audio_processors/format_types/LV2_SDK/sratom
        ${juce_SOURCE_DIR}/modules/juce_audio_processors/format_types/LV2_SDK/lilv
        ${juce_SOURCE_DIR}/modules/juce_audio_processors/format_types/LV2_SDK/lilv/src
)
target_compile_definitions(solstice_juce_headers
    INTERFACE
        JUCE_GLOBAL_MODULE_SETTINGS_INCLUDED=1
        JUCE_MODULE_AVAILABLE_juce_audio_basics=1
        JUCE_MODULE_AVAILABLE_juce_audio_devices=1
        JUCE_MODULE_AVAILABLE_juce_audio_formats=1
        JUCE_MODULE_AVAILABLE_juce_audio_processors=1
        JUCE_MODULE_AVAILABLE_juce_audio_utils=1
        JUCE_MODULE_AVAILABLE_juce_core=1
        JUCE_MODULE_AVAILABLE_juce_data_structures=1
        JUCE_MODULE_AVAILABLE_juce_events=1
        JUCE_MODULE_AVAILABLE_juce_graphics=1
        JUCE_MODULE_AVAILABLE_juce_gui_basics=1
        JUCE_MODULE_AVAILABLE_juce_gui_extra=1
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_PLUGINHOST_VST3=1
)
target_compile_options(solstice_juce_headers INTERFACE /bigobj)
target_link_libraries(solstice_juce_headers
    INTERFACE
        kernel32 user32 gdi32 winspool shell32 ole32 oleaut32 uuid comdlg32 advapi32
)

add_library(solstice_juce OBJECT cmake/SolsticeJuce.cpp)
target_link_libraries(solstice_juce
    PRIVATE
        juce::juce_audio_processors
        juce::juce_audio_utils
        juce::juce_audio_formats
        juce::juce_gui_basics
        juce::juce_gui_extra
)
target_link_libraries(solstice_juce INTERFACE solstice_juce_headers)

include(cmake/SolsticeTests.cmake)
enable_testing()

add_subdirectory(src/preset)
add_subdirectory(src/win)
add_subdirectory(src/setup)
add_subdirectory(src/host)
add_subdirectory(src/ui)
add_subdirectory(src/app)
add_subdirectory(tools)
add_subdirectory(tests)
