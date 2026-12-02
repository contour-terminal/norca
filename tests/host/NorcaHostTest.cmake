# SPDX-License-Identifier: Apache-2.0
#
# norca's host tests: the cases that test the agent orchestrator's own behaviour through a real Contour host,
# run against the module norca built (NORCA_WASM_MODULE). This file is not a project of its own: it is included
# into Contour's top-level project -- the checkout contour/SOURCE names -- once Contour's own directories are
# added (AttachNorca.cmake, which cmake/HostTests.cmake names as Contour's project include). Contour is the
# top-level project because it takes its version, its license and its readme from there.

# The zero-warning policy holds for what is norca's: the tests, not Contour.
set(PEDANTIC_COMPILER ON)
set(PEDANTIC_COMPILER_WERROR ON)
set(_norca_host_dir ${CMAKE_CURRENT_LIST_DIR})
include(${_norca_host_dir}/../../cmake/PedanticCompiler.cmake)

add_executable(norca_host_test
    ${_norca_host_dir}/test_main.cpp
    ${_norca_host_dir}/ConsentGolden_test.cpp
    ${_norca_host_dir}/DaemonGuest_test.cpp
    ${_norca_host_dir}/Dashboard_test.cpp
    ${_norca_host_dir}/DeclaredCleanup_test.cpp
    ${_norca_host_dir}/GuestFixtures.hpp
    ${_norca_host_dir}/Manifest_test.cpp
    ${_norca_host_dir}/Measure_test.cpp
    ${_norca_host_dir}/NorcaDashboard.hpp
    ${_norca_host_dir}/NorcaFixtures.hpp
    ${_norca_host_dir}/NorcaWorld.hpp
    ${_norca_host_dir}/ParseBudget_test.cpp
)
# An agent run end to end: its agents are a shell script on a PTY (POSIX).
if(NOT WIN32)
    target_sources(norca_host_test PRIVATE ${_norca_host_dir}/AgentRun_test.cpp)
endif()
# The tests name the backend they run on, as Contour's own do (vtextension_wamr, in this process): a test starts no
# extension host process, which the default backend of an out-of-process build would need.
# The tests include <host/...> for the helpers beside them; vthost and vtextension put Contour's src/ on the path.
target_include_directories(norca_host_test PRIVATE ${_norca_host_dir}/..)
target_link_libraries(norca_host_test PRIVATE
    vthost vtextension_wamr core::net_tls glaze::glaze core::testing Catch2::Catch2 contour_test_trace)
target_compile_definitions(norca_host_test PRIVATE
    NORCA_TEST_WASM="${NORCA_WASM_MODULE}"
    NORCA_TEST_TESTDATA="${NORCA_TESTDATA_DIR}"
    NORCA_TEST_CONTRACT_DIR="${NORCA_CONTRACT_DIR}"
    NORCA_TEST_MEASURE_STORE_DIR="${CMAKE_BINARY_DIR}/measure-store")
# An unoptimized tree runs Contour's interpreter unoptimized too: the measure cases' deadline allows for it.
target_compile_definitions(norca_host_test PRIVATE $<$<CONFIG:Debug>:NORCA_TEST_UNOPTIMIZED_HOST>)
if(NOT WIN32)
    # Catch2's TEST_CASE expands __COUNTER__, which Clang flags as a C2y extension under -Werror.
    target_compile_options(norca_host_test PRIVATE -Wno-c2y-extensions)
endif()

add_test(NAME norca_host_test COMMAND norca_host_test)
set_tests_properties(norca_host_test PROPERTIES LABELS daemon TIMEOUT 600)
