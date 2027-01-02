cmake_minimum_required(VERSION 3.22)

set(SOLSTICE_PACKAGE_JSON "${CMAKE_CURRENT_SOURCE_DIR}/package.json")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${SOLSTICE_PACKAGE_JSON}")
file(READ "${SOLSTICE_PACKAGE_JSON}" SOLSTICE_PACKAGE_JSON_TEXT)
string(JSON SOLSTICE_PACKAGE_VERSION ERROR_VARIABLE SOLSTICE_VERSION_ERROR
    GET "${SOLSTICE_PACKAGE_JSON_TEXT}" version)
if (SOLSTICE_VERSION_ERROR)
    message(FATAL_ERROR "Cannot read version from package.json: ${SOLSTICE_VERSION_ERROR}")
endif()

set(SOLSTICE_VERSION_OVERRIDE_VALUE "$ENV{SOLSTICE_VERSION_OVERRIDE}")
unset(SOLSTICE_VERSION_OVERRIDE CACHE)
if (SOLSTICE_VERSION_OVERRIDE_VALUE)
    set(SOLSTICE_PACKAGE_VERSION "${SOLSTICE_VERSION_OVERRIDE_VALUE}")
endif()

set(SOLSTICE_SEMVER_REGEX
    "^(0|[1-9][0-9]*)\\.(0|[1-9][0-9]*)\\.(0|[1-9][0-9]*)(-([0-9A-Za-z-]+(\\.[0-9A-Za-z-]+)*))?(\\+([0-9A-Za-z-]+(\\.[0-9A-Za-z-]+)*))?$")
if (NOT SOLSTICE_PACKAGE_VERSION MATCHES "${SOLSTICE_SEMVER_REGEX}")
    message(FATAL_ERROR "Invalid package.json version: ${SOLSTICE_PACKAGE_VERSION}")
endif()

set(SOLSTICE_VERSION_MAJOR "${CMAKE_MATCH_1}")
set(SOLSTICE_VERSION_MINOR "${CMAKE_MATCH_2}")
set(SOLSTICE_VERSION_PATCH "${CMAKE_MATCH_3}")
set(SOLSTICE_VERSION_PRERELEASE "${CMAKE_MATCH_5}")
foreach (component IN ITEMS
    "${SOLSTICE_VERSION_MAJOR}"
    "${SOLSTICE_VERSION_MINOR}"
    "${SOLSTICE_VERSION_PATCH}")
    if (component GREATER 65535)
        message(FATAL_ERROR "Package version component exceeds the Windows version limit: ${component}")
    endif()
endforeach()

if (SOLSTICE_VERSION_PRERELEASE)
    string(REPLACE "." ";" SOLSTICE_PRERELEASE_IDENTIFIERS
        "${SOLSTICE_VERSION_PRERELEASE}")
    foreach (identifier IN LISTS SOLSTICE_PRERELEASE_IDENTIFIERS)
        if (identifier MATCHES "^[0-9]+$")
            string(LENGTH "${identifier}" identifier_length)
            string(SUBSTRING "${identifier}" 0 1 identifier_start)
            if (identifier_length GREATER 1 AND identifier_start STREQUAL "0")
                message(FATAL_ERROR
                    "Invalid package.json prerelease identifier: ${identifier}")
            endif()
        endif()
    endforeach()
endif()

set(SOLSTICE_NUMERIC_VERSION
    "${SOLSTICE_VERSION_MAJOR}.${SOLSTICE_VERSION_MINOR}.${SOLSTICE_VERSION_PATCH}")

set(SOLSTICE_BUILD_CHANNEL "Local")
if (DEFINED ENV{SOLSTICE_BUILD_CHANNEL})
    set(SOLSTICE_BUILD_CHANNEL "$ENV{SOLSTICE_BUILD_CHANNEL}")
endif()
if (NOT SOLSTICE_BUILD_CHANNEL MATCHES "^(Stable|Dev|Local)$")
    message(FATAL_ERROR
        "Invalid SOLSTICE_BUILD_CHANNEL: ${SOLSTICE_BUILD_CHANNEL}")
endif()
set(SOLSTICE_BUILD_CHANNEL "${SOLSTICE_BUILD_CHANNEL}" CACHE STRING
    "Solstice update channel" FORCE)
set_property(CACHE SOLSTICE_BUILD_CHANNEL PROPERTY STRINGS Stable Dev Local)

# CMP0141 sets the MSVC debug format from CMAKE_MSVC_DEBUG_INFORMATION_FORMAT.
# CMake 3.22 to 3.24 do not have this policy and build without sccache.
if (WIN32 AND POLICY CMP0141)
    cmake_policy(SET CMP0141 NEW)
    set(CMAKE_POLICY_DEFAULT_CMP0141 NEW)

    # Use sccache when it is installed. Set CMAKE_CXX_COMPILER_LAUNCHER to an empty value to stop it.
    if (NOT DEFINED CMAKE_C_COMPILER_LAUNCHER AND NOT DEFINED CMAKE_CXX_COMPILER_LAUNCHER)
        if (SOLSTICE_SCCACHE AND NOT EXISTS "${SOLSTICE_SCCACHE}")
            unset(SOLSTICE_SCCACHE CACHE)
        endif()
        file(GLOB SOLSTICE_SCCACHE_WINGET_DIRS LIST_DIRECTORIES true
            "$ENV{LOCALAPPDATA}/Microsoft/WinGet/Packages/Mozilla.sccache_Microsoft.Winget.Source_8wekyb3d8bbwe/sccache-*")
        find_program(SOLSTICE_SCCACHE sccache HINTS ${SOLSTICE_SCCACHE_WINGET_DIRS})
        if (SOLSTICE_SCCACHE)
            set(CMAKE_C_COMPILER_LAUNCHER "${SOLSTICE_SCCACHE}")
            set(CMAKE_CXX_COMPILER_LAUNCHER "${SOLSTICE_SCCACHE}")
        endif()
    endif()

    # sccache cannot cache /Zi objects that share one PDB. /Z7 puts debug data in each object.
    if (CMAKE_CXX_COMPILER_LAUNCHER MATCHES "sccache")
        set(CMAKE_MSVC_DEBUG_INFORMATION_FORMAT "$<$<CONFIG:Debug,RelWithDebInfo>:Embedded>")
        message(STATUS "Compiler launcher: ${CMAKE_CXX_COMPILER_LAUNCHER}")
    else()
        set(CMAKE_MSVC_DEBUG_INFORMATION_FORMAT "$<$<CONFIG:Debug,RelWithDebInfo>:ProgramDatabase>")
    endif()
endif()

project(Solstice VERSION "${SOLSTICE_NUMERIC_VERSION}" LANGUAGES C CXX)
if (APPLE)
    enable_language(OBJC OBJCXX)
endif()

if (WIN32)
    # A build directory from before CMP0141 keeps /Zi in its cached flags.
    # CMAKE_MSVC_DEBUG_INFORMATION_FORMAT now sets the debug format.
    if (POLICY CMP0141)
        foreach (lang IN ITEMS C CXX)
            foreach (config IN ITEMS DEBUG RELWITHDEBINFO)
                string(REGEX REPLACE "(^| )[/-]Z[iI7]( |$)" " "
                    CMAKE_${lang}_FLAGS_${config} "${CMAKE_${lang}_FLAGS_${config}}")
            endforeach()
        endforeach()
    endif()

    # A new Windows installation has no Visual C++ runtime. Static linking lets the app, the helpers, and the VST3 start
    # without it.
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

set(SOLSTICE_GENERATED_INCLUDE_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated")
configure_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/SolsticeVersion.h.in"
    "${SOLSTICE_GENERATED_INCLUDE_DIR}/SolsticeVersion.h"
    @ONLY)
add_library(solstice_version INTERFACE)
target_include_directories(solstice_version
    INTERFACE "${SOLSTICE_GENERATED_INCLUDE_DIR}")
# About Solstice shows the Git commit of the build. The target runs at each build. The header changes only when the
# commit changes, so an unchanged commit rebuilds nothing.
add_custom_target(solstice_commit
    COMMAND "${CMAKE_COMMAND}"
        "-DSOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}"
        "-DOUTPUT=${SOLSTICE_GENERATED_INCLUDE_DIR}/SolsticeCommit.h"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/WriteCommit.cmake"
    BYPRODUCTS "${SOLSTICE_GENERATED_INCLUDE_DIR}/SolsticeCommit.h"
    VERBATIM)
add_dependencies(solstice_version solstice_commit)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if (NOT WIN32 AND NOT UNIX)
    message(FATAL_ERROR "Solstice supports Windows, Linux, and macOS.")
endif()

if (NOT WIN32)
    set(CMAKE_POSITION_INDEPENDENT_CODE ON)
endif()

if (MSVC)
    add_compile_options(/W4 /permissive- /utf-8 /EHsc)
endif()

if (WIN32)
    add_compile_definitions(UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
endif()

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

if (CMAKE_VERSION VERSION_GREATER_EQUAL 4.0 AND NOT DEFINED CMAKE_POLICY_VERSION_MINIMUM)
    set(CMAKE_POLICY_VERSION_MINIMUM 3.5)
endif()

FetchContent_MakeAvailable(JUCE doctest)

include(cmake/SolsticeArchitecture.cmake)
solstice_select_architecture(
    SOLSTICE_ARCH
    "${SOLSTICE_ARCH}"
    "${CMAKE_CXX_COMPILER_ARCHITECTURE_ID}"
    "${CMAKE_SYSTEM_PROCESSOR}")
if (WIN32)
    if (SOLSTICE_ARCH STREQUAL "arm64")
        set(SOLSTICE_NATIVE_ARCH arm64)
        set(SOLSTICE_ONNX_ARCH arm64)
        set(SOLSTICE_ONNX_HASH 5eacf4eb3bee0cc99e280ddef563c90c561de61b1e08809fe648922326e3ce50)
    else()
        set(SOLSTICE_NATIVE_ARCH x64)
        set(SOLSTICE_ONNX_ARCH x64)
        set(SOLSTICE_ONNX_HASH aaa1d04fcf86bd31e84b90bc0cbde80e632bd0720dcc5d8ba05c4fe45c09d127)
    endif()
    FetchContent_Declare(
        onnxruntime
        URL https://github.com/microsoft/onnxruntime/releases/download/v1.32.0/onnxruntime-win-${SOLSTICE_ONNX_ARCH}-1.32.0.zip
        URL_HASH SHA256=${SOLSTICE_ONNX_HASH}
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    )
    FetchContent_GetProperties(onnxruntime)
    if (NOT onnxruntime_POPULATED)
        FetchContent_Populate(onnxruntime)
    endif()

    set(SOLSTICE_ONNXRUNTIME_DIR "${onnxruntime_SOURCE_DIR}")
    add_library(solstice_onnxruntime SHARED IMPORTED GLOBAL)
    set_target_properties(solstice_onnxruntime PROPERTIES
        IMPORTED_IMPLIB "${SOLSTICE_ONNXRUNTIME_DIR}/lib/onnxruntime.lib"
        IMPORTED_LOCATION "${SOLSTICE_ONNXRUNTIME_DIR}/lib/onnxruntime.dll"
        INTERFACE_INCLUDE_DIRECTORIES "${SOLSTICE_ONNXRUNTIME_DIR}/include")

    # The YouTube sign-in page of PRISM hosts the Microsoft Edge WebView2 runtime of Windows.
    # The static loader finds that runtime, so Solstice ships no WebView2 DLL.
    FetchContent_Declare(
        webview2
        URL https://www.nuget.org/api/v2/package/Microsoft.Web.WebView2/1.0.4191.47
        URL_HASH SHA256=f492bbf547d0da329553b6727435b677579b1e9f91cc9e4a1ad029366d5f23d0
        DOWNLOAD_NAME microsoft.web.webview2.1.0.4191.47.zip
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    )
    FetchContent_GetProperties(webview2)
    if (NOT webview2_POPULATED)
        FetchContent_Populate(webview2)
    endif()
    add_library(solstice_webview2 STATIC IMPORTED GLOBAL)
    set_target_properties(solstice_webview2 PROPERTIES
        IMPORTED_LOCATION "${webview2_SOURCE_DIR}/build/native/${SOLSTICE_NATIVE_ARCH}/WebView2LoaderStatic.lib"
        INTERFACE_INCLUDE_DIRECTORIES "${webview2_SOURCE_DIR}/build/native/include")
    if (DEFINED ENV{VCToolsRedistDir} AND NOT "$ENV{VCToolsRedistDir}" STREQUAL "")
        set(SOLSTICE_VC_RUNTIME_DIR "$ENV{VCToolsRedistDir}${SOLSTICE_NATIVE_ARCH}/Microsoft.VC143.CRT")
    else()
        get_filename_component(SOLSTICE_VC_ROOT "${CMAKE_CXX_COMPILER}" DIRECTORY)
        get_filename_component(SOLSTICE_VC_ROOT "${SOLSTICE_VC_ROOT}/../../../../../../" ABSOLUTE)
        file(GLOB SOLSTICE_VC_RUNTIME_DIRS
            "${SOLSTICE_VC_ROOT}/Redist/MSVC/*/${SOLSTICE_NATIVE_ARCH}/Microsoft.VC143.CRT")
        if (SOLSTICE_VC_RUNTIME_DIRS)
            list(GET SOLSTICE_VC_RUNTIME_DIRS -1 SOLSTICE_VC_RUNTIME_DIR)
        endif()
    endif()
    set(SOLSTICE_VC_RUNTIME_FILES
        "${SOLSTICE_VC_RUNTIME_DIR}/msvcp140.dll"
        "${SOLSTICE_VC_RUNTIME_DIR}/msvcp140_1.dll"
        "${SOLSTICE_VC_RUNTIME_DIR}/vcruntime140.dll"
        "${SOLSTICE_VC_RUNTIME_DIR}/vcruntime140_1.dll")
    foreach(runtime_file IN LISTS SOLSTICE_VC_RUNTIME_FILES)
        if (NOT EXISTS "${runtime_file}")
            message(FATAL_ERROR
                "ONNX Runtime requires the Visual C++ redistributable: ${runtime_file}")
        endif()
    endforeach()
elseif (APPLE)
    if (NOT SOLSTICE_ARCH STREQUAL "arm64")
        message(FATAL_ERROR "Solstice macOS builds support arm64 only.")
    endif()
    set(SOLSTICE_NATIVE_ARCH arm64)
    set(SOLSTICE_ONNX_ARCH arm64)
    set(SOLSTICE_ONNX_HASH 8ddca23f532b9d4fbb279ba9b08dab6c0ac94fdc9aec2eb44a1db7049216c043)
    FetchContent_Declare(
        onnxruntime
        URL https://github.com/microsoft/onnxruntime/releases/download/v1.32.0/onnxruntime-osx-${SOLSTICE_ONNX_ARCH}-1.32.0.tgz
        URL_HASH SHA256=${SOLSTICE_ONNX_HASH}
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    )
    FetchContent_GetProperties(onnxruntime)
    if (NOT onnxruntime_POPULATED)
        FetchContent_Populate(onnxruntime)
    endif()

    set(SOLSTICE_ONNXRUNTIME_DIR "${onnxruntime_SOURCE_DIR}")
    set(SOLSTICE_ONNXRUNTIME_DYLIB "${SOLSTICE_ONNXRUNTIME_DIR}/lib/libonnxruntime.1.32.0.dylib")
    add_library(solstice_onnxruntime SHARED IMPORTED GLOBAL)
    set_target_properties(solstice_onnxruntime PROPERTIES
        IMPORTED_LOCATION "${SOLSTICE_ONNXRUNTIME_DYLIB}"
        INTERFACE_INCLUDE_DIRECTORIES "${SOLSTICE_ONNXRUNTIME_DIR}/include")

    find_package(Threads REQUIRED)
else()
    if (SOLSTICE_ARCH STREQUAL "arm64")
        set(SOLSTICE_NATIVE_ARCH arm64)
        set(SOLSTICE_ONNX_ARCH aarch64)
        set(SOLSTICE_ONNX_HASH 81a46251dd90da4122f4b9ceb4433f836fbc79ee1eddffca7c09033af81a1939)
    else()
        set(SOLSTICE_NATIVE_ARCH x64)
        set(SOLSTICE_ONNX_ARCH x64)
        set(SOLSTICE_ONNX_HASH bb169b7e374731730d2ae406fb39de7be4b315f413a9132efe896261c31bb503)
    endif()
    FetchContent_Declare(
        onnxruntime
        URL https://github.com/microsoft/onnxruntime/releases/download/v1.32.0/onnxruntime-linux-${SOLSTICE_ONNX_ARCH}-1.32.0.tgz
        URL_HASH SHA256=${SOLSTICE_ONNX_HASH}
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    )
    FetchContent_GetProperties(onnxruntime)
    if (NOT onnxruntime_POPULATED)
        FetchContent_Populate(onnxruntime)
    endif()

    set(SOLSTICE_ONNXRUNTIME_DIR "${onnxruntime_SOURCE_DIR}")
    set(SOLSTICE_ONNXRUNTIME_SO "${SOLSTICE_ONNXRUNTIME_DIR}/lib/libonnxruntime.so.1.32.0")
    add_library(solstice_onnxruntime SHARED IMPORTED GLOBAL)
    set_target_properties(solstice_onnxruntime PROPERTIES
        IMPORTED_LOCATION "${SOLSTICE_ONNXRUNTIME_SO}"
        IMPORTED_SONAME "libonnxruntime.so.1"
        INTERFACE_INCLUDE_DIRECTORIES "${SOLSTICE_ONNXRUNTIME_DIR}/include")

    find_package(PkgConfig REQUIRED)
    find_package(Threads REQUIRED)
    pkg_check_modules(SOLSTICE_LINUX_DEPS REQUIRED IMPORTED_TARGET
        alsa
        freetype2
        fontconfig
        x11
        xext
        xrandr
        xinerama
        xcursor
        xcomposite
    )
endif()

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
        JUCE_CATCH_UNHANDLED_EXCEPTIONS=1
        JUCE_MODULE_AVAILABLE_juce_audio_basics=1
        JUCE_MODULE_AVAILABLE_juce_audio_devices=1
        JUCE_MODULE_AVAILABLE_juce_audio_formats=1
        JUCE_MODULE_AVAILABLE_juce_audio_processors=1
        JUCE_MODULE_AVAILABLE_juce_audio_utils=1
        JUCE_MODULE_AVAILABLE_juce_core=1
        JUCE_MODULE_AVAILABLE_juce_data_structures=1
        JUCE_MODULE_AVAILABLE_juce_dsp=1
        JUCE_MODULE_AVAILABLE_juce_events=1
        JUCE_MODULE_AVAILABLE_juce_graphics=1
        JUCE_MODULE_AVAILABLE_juce_gui_basics=1
        JUCE_MODULE_AVAILABLE_juce_gui_extra=1
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_USE_FLAC=1
        JUCE_USE_OGGVORBIS=0
        JUCE_PLUGINHOST_VST3=1
)
if (WIN32)
    target_compile_options(solstice_juce_headers INTERFACE /bigobj)
    target_link_libraries(solstice_juce_headers
        INTERFACE
            kernel32 user32 gdi32 winspool shell32 ole32 oleaut32 uuid comdlg32 advapi32
    )
elseif (APPLE)
    target_link_libraries(solstice_juce_headers
        INTERFACE
            "-framework Accelerate"
            "-framework AudioToolbox"
            "-framework Carbon"
            "-framework Cocoa"
            "-framework CoreAudio"
            "-framework CoreFoundation"
            "-framework CoreGraphics"
            "-framework CoreMIDI"
            "-framework CoreServices"
            "-framework Foundation"
            "-framework IOKit"
            "-framework Metal"
            "-framework MetalKit"
            "-framework QuartzCore"
            "-framework Security"
            "-framework UniformTypeIdentifiers"
            Threads::Threads
    )
else()
    target_compile_definitions(solstice_juce_headers
        INTERFACE
            JUCE_ALSA=1
            JUCE_JACK=1
            JUCE_DISPLAY_SPLASH_SCREEN=0
    )
    target_link_libraries(solstice_juce_headers
        INTERFACE
            PkgConfig::SOLSTICE_LINUX_DEPS
            Threads::Threads
            ${CMAKE_DL_LIBS}
            rt
    )
endif()

add_library(solstice_juce OBJECT cmake/SolsticeJuce.cpp)
target_link_libraries(solstice_juce
    PRIVATE
        juce::juce_audio_processors
        juce::juce_audio_utils
        juce::juce_audio_formats
        juce::juce_dsp
        juce::juce_gui_basics
        juce::juce_gui_extra
)
target_link_libraries(solstice_juce PUBLIC solstice_juce_headers)

include(cmake/SolsticeTests.cmake)
enable_testing()

add_subdirectory(src/preset)
add_subdirectory(src/prism)
add_subdirectory(src/synth)
add_subdirectory(src/win)
add_subdirectory(src/soundpacks)
add_subdirectory(src/setup)
add_subdirectory(src/host)
add_subdirectory(src/ui)
add_subdirectory(src/editor)
add_subdirectory(src/plugin)
add_subdirectory(src/app)
add_subdirectory(tools)
add_subdirectory(tests)

if (WIN32)
    # JUCE does not recreate a resource file that already exists after the app version changes.
    foreach (target IN ITEMS Solstice solstice-component-gallery)
        get_target_property(juce_library_code "${target}" JUCE_GENERATED_SOURCES_DIRECTORY)
        set(resource_file "${juce_library_code}/${target}_resources.rc")
        set(version_stamp "${juce_library_code}/${target}_resources.version")
        set(resource_version "")
        if (EXISTS "${version_stamp}")
            file(READ "${version_stamp}" resource_version)
        endif()
        if (NOT resource_version STREQUAL SOLSTICE_PACKAGE_VERSION)
            file(REMOVE "${resource_file}")
        endif()
        file(WRITE "${version_stamp}" "${SOLSTICE_PACKAGE_VERSION}")
    endforeach()
endif()
