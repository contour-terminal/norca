# SPDX-License-Identifier: Apache-2.0
#
# The project fetches what it builds with, pinned by commit (a tag can be moved): Catch2, glaze, libunicode and core-cpp. A WebAssembly guest's
# sub-build is a top-level project too, and is handed the sources the host build fetched
# (cmake/NorcaWasiGuest.cmake) through FETCHCONTENT_SOURCE_DIR_<NAME>, so it fetches nothing.
# A target the including project defines already is used as it is, and not fetched.
#
# Each dependency lands with the first code that uses it.

include(FetchContent)

set(NORCA_CATCH2_COMMIT "6e79e682b726f524310d55dec8ddac4e9c52fb5f") # Catch2 v3.4.0
set(NORCA_GLAZE_VERSION "9.0.0")
set(NORCA_GLAZE_SHA256 "dd7b033c5bf6e4308615bb7834c541291d5b20f64121d9a68222a39414635517")
set(NORCA_CORE_CPP_COMMIT "cd1ea902a44be89194bcbba4894336d64332ff02") # core-cpp v0.24.0
set(NORCA_LIBUNICODE_COMMIT "25909cde69eac9b926c3fc50b5636177bba921ac") # libunicode v0.9.5

# Fetches a dependency unless the including project defines its target already.
macro(norca_require target name)
    if(NOT TARGET ${target})
        message(STATUS "norca: fetching ${name}")
        FetchContent_Declare(${name} ${ARGN})
        FetchContent_MakeAvailable(${name})
    endif()
endmacro()

# Defines glaze::glaze, header-only, over the include directories given -- as Contour defines it, which this
# mirrors.
function(norca_define_glaze)
    add_library(glaze_glaze INTERFACE)
    add_library(glaze::glaze ALIAS glaze_glaze)
    target_compile_features(glaze_glaze INTERFACE cxx_std_23)
    target_include_directories(glaze_glaze SYSTEM INTERFACE ${ARGN})
    if(MSVC)
        target_compile_options(glaze_glaze INTERFACE /Zc:preprocessor /permissive- /Zc:lambda)
    else()
        target_compile_options(glaze_glaze INTERFACE -Wno-missing-braces)
    endif()
endfunction()

# glaze, the core's JSON reader. Its sources are fetched, or taken from FETCHCONTENT_SOURCE_DIR_GLAZE; its own
# CMakeLists is never run (glaze 9 requires CMake 3.31, newer than this project does): SOURCE_SUBDIR names a
# directory without one, so MakeAvailable only populates the sources.
norca_require(glaze::glaze glaze
    URL "https://github.com/stephenberry/glaze/archive/refs/tags/v${NORCA_GLAZE_VERSION}.tar.gz"
    URL_HASH SHA256=${NORCA_GLAZE_SHA256}
    DOWNLOAD_EXTRACT_TIMESTAMP ON
    SOURCE_SUBDIR "norca-header-only"
)
if(NOT TARGET glaze::glaze)
    norca_define_glaze("$<BUILD_INTERFACE:${glaze_SOURCE_DIR}/include>")
endif()

if(NORCA_TESTING)
    norca_require(Catch2::Catch2 Catch2
        GIT_REPOSITORY https://github.com/catchorg/Catch2.git
        GIT_TAG ${NORCA_CATCH2_COMMIT}
        SYSTEM
    )
endif()

# core-cpp: the headless terminal UI the dashboard is drawn with (core::tui_core), and core::testing for the
# tests. Both come from one core-cpp; it is fetched once when either is missing.
set(_norca_core_cpp_targets core::tui_core)
if(NORCA_TESTING)
    list(APPEND _norca_core_cpp_targets core::testing)
endif()
set(_norca_core_cpp_missing "")
foreach(_target IN LISTS _norca_core_cpp_targets)
    if(NOT TARGET ${_target} AND NOT _norca_core_cpp_missing)
        set(_norca_core_cpp_missing ${_target})
    endif()
endforeach()

if(_norca_core_cpp_missing)
    # libunicode, which core::tui_core links, comes first, so that core-cpp takes it from here and fetches
    # nothing itself. Just the library: no tests, tools or examples. A WebAssembly guest's sub-build is handed
    # its source tree (FETCHCONTENT_SOURCE_DIR_LIBUNICODE) with the tables a native build generated, since the
    # generator cannot run there, and builds it without SIMD, which wasi-sdk's libc++ lacks.
    set(LIBUNICODE_TESTING OFF)
    set(LIBUNICODE_BENCHMARK OFF)
    set(LIBUNICODE_TOOLS OFF)
    set(LIBUNICODE_EXAMPLES OFF)
    set(LIBUNICODE_BUILD_STATIC ON)
    if(CMAKE_SYSTEM_NAME STREQUAL "WASI")
        set(LIBUNICODE_SIMD_IMPLEMENTATION "none" CACHE STRING "libunicode: SIMD implementation to use" FORCE)
    endif()
    norca_require(unicode::unicode libunicode
        GIT_REPOSITORY https://github.com/contour-terminal/libunicode.git
        GIT_TAG ${NORCA_LIBUNICODE_COMMIT}
        SYSTEM
    )
    # Without SIMD, libunicode's scan.cpp leaves a template unused; the fix belongs in libunicode, and core-cpp
    # silences it on a libunicode it builds itself the same way, on that target alone.
    if(CMAKE_SYSTEM_NAME STREQUAL "WASI" AND TARGET unicode)
        target_compile_options(unicode PRIVATE -Wno-unused-template)
    endif()

    # Just the modules this project links: the headless TUI and not the terminal half, no TLS, no systemd,
    # none of core-cpp's own tests, and nothing fetched behind this project's back.
    set(CORE_CPP_TESTING OFF)
    set(CORE_CPP_CATCH2_MAIN OFF)
    set(CORE_CPP_BUILD_EXAMPLES OFF)
    set(CORE_CPP_INSTALL OFF)
    set(CORE_CPP_FETCH_DEPS OFF)
    set(CORE_CPP_WITH_TUI OFF)
    set(CORE_CPP_WITH_TUI_CORE ON)
    set(CORE_CPP_WITH_TUI_OUTPUT ON)
    set(CORE_CPP_WITH_TLS OFF)
    set(CORE_CPP_WITH_SYSTEMD OFF)
endif()
if(_norca_core_cpp_missing)
    norca_require(${_norca_core_cpp_missing} core-cpp
        GIT_REPOSITORY https://github.com/contour-terminal/core-cpp.git
        GIT_TAG ${NORCA_CORE_CPP_COMMIT}
        SYSTEM
    )
endif()
