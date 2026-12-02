# SPDX-License-Identifier: Apache-2.0
#
# The host tests: norca's own behaviour, checked through a real Contour host (tests/host). Contour is built at the
# commit contour/SOURCE names, from a checkout NORCA_CONTOUR_SOURCE_DIR points at, in a build
# of its own: Contour is a top-level project, and its tree and norca's would clash on core-cpp's, glaze's and
# Catch2's targets. Contour is the top-level project there (it takes its version and license from its own
# source directory) and tests/host joins it (tests/host/AttachNorca.cmake). This project builds the module that
# build loads, and runs it.
#
# Included last by the top-level CMakeLists.txt, after the guest's targets.

set(NORCA_CONTOUR_CMAKE_ARGS "" CACHE STRING "Further arguments for Contour's configure, as a list: CI builds Contour's third parties from source when the system's were built against another standard library")
option(NORCA_HOST_TESTS_ALLOW_UNPINNED "Let the host tests run against a Contour checkout that is not the commit contour/SOURCE names (local work only)" OFF)

if(NOT NORCA_GUEST)
    message(FATAL_ERROR "NORCA_HOST_TESTS runs the host tests against the built module: it needs NORCA_GUEST (a WASI C++ toolchain, see cmake/NorcaWasiGuest.cmake)")
endif()
if(NOT NORCA_CONTOUR_SOURCE_DIR)
    message(FATAL_ERROR "NORCA_HOST_TESTS needs NORCA_CONTOUR_SOURCE_DIR: a Contour checkout at the commit named in contour/SOURCE")
endif()
cmake_path(ABSOLUTE_PATH NORCA_CONTOUR_SOURCE_DIR BASE_DIRECTORY "${CMAKE_SOURCE_DIR}" NORMALIZE
           OUTPUT_VARIABLE _norca_contour_dir)

# The checkout must be the commit contour/SOURCE pins: a test run against another one says nothing about it.
file(STRINGS "${CMAKE_CURRENT_LIST_DIR}/../contour/SOURCE" _norca_contour_pin LIMIT_COUNT 1 REGEX "^[0-9a-f]+$")
find_program(_norca_git git)
if(_norca_git AND _norca_contour_pin)
    execute_process(COMMAND "${_norca_git}" -C "${_norca_contour_dir}" rev-parse HEAD
                    OUTPUT_VARIABLE _norca_contour_head OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
    if(NOT _norca_contour_head MATCHES "^${_norca_contour_pin}")
        if(NORCA_HOST_TESTS_ALLOW_UNPINNED)
            message(WARNING "NORCA_CONTOUR_SOURCE_DIR is at '${_norca_contour_head}', contour/SOURCE names '${_norca_contour_pin}' (NORCA_HOST_TESTS_ALLOW_UNPINNED)")
        else()
            message(FATAL_ERROR "NORCA_CONTOUR_SOURCE_DIR is at '${_norca_contour_head}', but contour/SOURCE names '${_norca_contour_pin}': "
                                "the host tests say nothing about norca unless they run against the pinned Contour. "
                                "For local work against another commit or a dirty tree, pass -DNORCA_HOST_TESTS_ALLOW_UNPINNED=ON.")
        endif()
    endif()
endif()

include(ExternalProject)
enable_testing()
# Contour: its daemon world, the extension host and their test support, with no GUI and none of its own guests or
# the orchestrator it still carries until it drops it. Compiler and flags are handed down as they are: Contour
# and the tests are built as this project is.
set(_norca_host_args
    -DCMAKE_PROJECT_contour_INCLUDE=${CMAKE_CURRENT_SOURCE_DIR}/tests/host/AttachNorca.cmake
    -DCONTOUR_EXTENSIONS=ON
    -DCONTOUR_TESTING=ON
    -DCONTOUR_FRONTEND_GUI=OFF
    -DCONTOUR_EXTENSIONS_BUNDLED=OFF
    -DCONTOUR_EXTENSIONS_ORCHESTRATOR_GUEST=OFF
    -DORCHESTRATOR_TESTING=OFF
    -DNORCA_WASM_MODULE=${NORCA_WASM_MODULE}
    -DNORCA_TESTDATA_DIR=${CMAKE_CURRENT_SOURCE_DIR}/src/norca/core/testdata
    -DNORCA_CONTRACT_DIR=${CMAKE_CURRENT_SOURCE_DIR}/contract
    -DCMAKE_BUILD_TYPE=${CMAKE_BUILD_TYPE}
    -DCMAKE_C_COMPILER=${CMAKE_C_COMPILER}
    -DCMAKE_CXX_COMPILER=${CMAKE_CXX_COMPILER}
    -DCMAKE_CXX_FLAGS=${CMAKE_CXX_FLAGS}
    -DCMAKE_EXE_LINKER_FLAGS=${CMAKE_EXE_LINKER_FLAGS}
    -DCMAKE_SHARED_LINKER_FLAGS=${CMAKE_SHARED_LINKER_FLAGS}
    -DCMAKE_MODULE_LINKER_FLAGS=${CMAKE_MODULE_LINKER_FLAGS})
list(APPEND _norca_host_args ${NORCA_CONTOUR_CMAKE_ARGS})
if(CMAKE_OSX_SYSROOT)
    list(APPEND _norca_host_args -DCMAKE_OSX_SYSROOT=${CMAKE_OSX_SYSROOT})
endif()
if(CMAKE_OSX_DEPLOYMENT_TARGET)
    list(APPEND _norca_host_args -DCMAKE_OSX_DEPLOYMENT_TARGET=${CMAKE_OSX_DEPLOYMENT_TARGET})
endif()
foreach(_var IN ITEMS ZLIB_INCLUDE_DIR ZLIB_LIBRARY)
    if(${_var})
        list(APPEND _norca_host_args -D${_var}=${${_var}})
    endif()
endforeach()

# target: norca_host_test builds Contour's part of the tests and the tests' executable, host-tests/.../norca_host_test.
ExternalProject_Add(norca_host_test
    SOURCE_DIR "${_norca_contour_dir}"
    BINARY_DIR "${CMAKE_BINARY_DIR}/host-tests"
    CMAKE_GENERATOR "${CMAKE_GENERATOR}"
    CMAKE_ARGS ${_norca_host_args}
    BUILD_COMMAND ${CMAKE_COMMAND} --build <BINARY_DIR> --target norca_host_test
    BUILD_ALWAYS ON
    INSTALL_COMMAND ""
    DEPENDS norca_wasm_cxx)

add_test(NAME norca_host_test
         COMMAND ${CMAKE_CTEST_COMMAND} --test-dir ${CMAKE_BINARY_DIR}/host-tests -R "^norca_host_test$" --output-on-failure)
set_tests_properties(norca_host_test PROPERTIES LABELS "daemon;host" TIMEOUT 900)
