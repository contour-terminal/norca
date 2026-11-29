# SPDX-License-Identifier: Apache-2.0
#
# The agent orchestrator: a project of its own. Its contract with Contour is the daemon extension world
# (wit/daemon/), the manifest and the `contour agent` verbs; it includes nothing of Contour's sources.
cmake_minimum_required(VERSION 3.25 FATAL_ERROR)
project(orchestrator LANGUAGES CXX)

if(PROJECT_IS_TOP_LEVEL)
    set(CMAKE_CXX_STANDARD 23)
    set(CMAKE_CXX_STANDARD_REQUIRED ON)
    set(CMAKE_CXX_EXTENSIONS OFF)
    # A top-level build is held to the zero-warning policy; a guest's sub-build, which takes this directory as a
    # subdirectory, leaves both off (see cmake/PedanticCompiler.cmake).
    set(PEDANTIC_COMPILER ON CACHE BOOL "Compile the project with almost all warnings turned on.")
    set(PEDANTIC_COMPILER_WERROR ON CACHE BOOL "Enables -Werror to force warnings to be treated as errors.")
endif()

option(ORCHESTRATOR_TESTING "Build the unit tests" ${PROJECT_IS_TOP_LEVEL})
# The guest is built by default where a WASI toolchain is named; a guest's own sub-build never builds itself.
set(_orchestrator_guest_default OFF)
if(PROJECT_IS_TOP_LEVEL AND NOT CMAKE_SYSTEM_NAME STREQUAL "WASI" AND (WASI_SDK_PREFIX OR NOT "$ENV{WASI_SDK_PREFIX}" STREQUAL ""))
    set(_orchestrator_guest_default ON)
endif()
option(ORCHESTRATOR_GUEST "Build the WebAssembly module (needs a WASI C++ toolchain, see cmake/NorcaWasiGuest.cmake)" ${_orchestrator_guest_default})

include(${CMAKE_CURRENT_LIST_DIR}/cmake/Dependencies.cmake)

# After the dependencies: the warnings are directory-scoped and apply to the targets created from here on, and a
# third party is not held to this project's policy.
include(${CMAKE_CURRENT_LIST_DIR}/cmake/PedanticCompiler.cmake)

# The sans-IO core.
add_library(orchestrator_core STATIC
    src/norca/core/Agents.cpp
    src/norca/core/Agents.hpp
    src/norca/core/AppliesTo.hpp
    src/norca/core/ArgumentKinds.hpp
    src/norca/core/Automation.cpp
    src/norca/core/Automation.hpp
    src/norca/core/AutomationRules.hpp
    src/norca/core/Board.hpp
    src/norca/core/Commands.cpp
    src/norca/core/Commands.hpp
    src/norca/core/Config.cpp
    src/norca/core/Config.hpp
    src/norca/core/ConfigJson.hpp
    src/norca/core/DashboardKeys.cpp
    src/norca/core/DashboardKeys.hpp
    src/norca/core/Engine.cpp
    src/norca/core/Engine.hpp
    src/norca/core/EngineDetail.hpp
    src/norca/core/EngineAutomation.cpp
    src/norca/core/EngineDispatch.cpp
    src/norca/core/EngineFolds.cpp
    src/norca/core/EnginePoll.cpp
    src/norca/core/EngineStats.cpp
    src/norca/core/EngineTranscript.cpp
    src/norca/core/EngineWork.cpp
    src/norca/core/FailureWords.cpp
    src/norca/core/FailureWords.hpp
    src/norca/core/Finished.cpp
    src/norca/core/Finished.hpp
    src/norca/core/GitHub.cpp
    src/norca/core/GitHub.hpp
    src/norca/core/GitHubJson.hpp
    src/norca/core/GitLab.cpp
    src/norca/core/GitLab.hpp
    src/norca/core/GitLabJson.hpp
    src/norca/core/Hooks.cpp
    src/norca/core/Hooks.hpp
    src/norca/core/HostPaths.cpp
    src/norca/core/HostPaths.hpp
    src/norca/core/HooksJson.hpp
    src/norca/core/IssueSources.cpp
    src/norca/core/IssueSources.hpp
    src/norca/core/Jira.cpp
    src/norca/core/Jira.hpp
    src/norca/core/JiraJson.hpp
    src/norca/core/Json.hpp
    src/norca/core/JsonPrefix.cpp
    src/norca/core/JsonPrefix.hpp
    src/norca/core/Model.cpp
    src/norca/core/Model.hpp
    src/norca/core/Naming.cpp
    src/norca/core/Naming.hpp
    src/norca/core/NavKeys.cpp
    src/norca/core/NavKeys.hpp
    src/norca/core/OperationState.cpp
    src/norca/core/OperationState.hpp
    src/norca/core/Overloaded.hpp
    src/norca/core/Permissions.cpp
    src/norca/core/Permissions.hpp
    src/norca/core/PermissionsJson.hpp
    src/norca/core/Plugins.cpp
    src/norca/core/Plugins.hpp
    src/norca/core/PluginsJson.hpp
    src/norca/core/Prompt.cpp
    src/norca/core/QuickReplies.cpp
    src/norca/core/QuickReplies.hpp
    src/norca/core/Prompt.hpp
    src/norca/core/Provider.cpp
    src/norca/core/Provider.hpp
    src/norca/core/Run.cpp
    src/norca/core/Run.hpp
    src/norca/core/Reconcile.cpp
    src/norca/core/Record.cpp
    src/norca/core/Record.hpp
    src/norca/core/Reconcile.hpp
    src/norca/core/RunJson.hpp
    src/norca/core/Sanitize.cpp
    src/norca/core/Sanitize.hpp
    src/norca/core/Spelling.hpp
    src/norca/core/Stats.cpp
    src/norca/core/Stats.hpp
    src/norca/core/TaskRoles.hpp
    src/norca/core/Timeline.cpp
    src/norca/core/Timeline.hpp
    src/norca/core/Timestamps.cpp
    src/norca/core/Timestamps.hpp
    src/norca/core/Transcript.cpp
    src/norca/core/Transcript.hpp
    src/norca/core/TranscriptJson.hpp
    src/norca/core/Utf8.hpp
    src/norca/core/Uuid.cpp
    src/norca/core/Uuid.hpp
    src/norca/core/WorkItems.cpp
    src/norca/core/WorkGroups.hpp
    src/norca/core/WorkItems.hpp
)
target_compile_features(orchestrator_core PUBLIC cxx_std_23)
# PRIVATE: glaze stays in the .cpp files, and no header of the core may pull it in (scripts/include-budget.txt).
target_link_libraries(orchestrator_core PRIVATE glaze::glaze)
# The include root is src/, so that sources spell <orchestrator/core/X.hpp> (<core/...> is core-cpp's). The sources
# live in src/norca/ already; until the rename the project's name is a link made in the build tree.
file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/include")
file(CREATE_LINK "${CMAKE_CURRENT_SOURCE_DIR}/src/norca" "${CMAKE_CURRENT_BINARY_DIR}/include/orchestrator" SYMBOLIC)
target_include_directories(orchestrator_core PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_BINARY_DIR}/include>
)

# The dashboard: the engine's lists drawn with core-cpp's headless terminal UI, laid out by breakpoint. Guest code
# like the core: the guest serves it in its tab, and the native build tests it against golden screens.
add_library(orchestrator_view STATIC
    src/norca/view/Actions.cpp
    src/norca/view/Actions.hpp
    src/norca/view/Attention.cpp
    src/norca/view/Attention.hpp
    src/norca/view/HitMap.cpp
    src/norca/view/HitMap.hpp
    src/norca/view/Band.hpp
    src/norca/view/Dashboard.cpp
    src/norca/view/Dashboard.hpp
    src/norca/view/Fleet.cpp
    src/norca/view/Fleet.hpp
    src/norca/view/Focus.cpp
    src/norca/view/Focus.hpp
    src/norca/view/DispatchForm.cpp
    src/norca/view/DispatchForm.hpp
    src/norca/view/Keys.cpp
    src/norca/view/Keys.hpp
    src/norca/view/LazyLines.hpp
    src/norca/view/NavInput.cpp
    src/norca/view/NavInput.hpp
    src/norca/view/Palette.cpp
    src/norca/view/Palette.hpp
    src/norca/view/RowMenu.cpp
    src/norca/view/RowMenu.hpp
    src/norca/view/Sections.cpp
    src/norca/view/Sections.hpp
    src/norca/view/StartDialog.cpp
    src/norca/view/StartDialog.hpp
    src/norca/view/TaskBox.cpp
    src/norca/view/TaskBox.hpp
    src/norca/view/BoardMarkdown.cpp
    src/norca/view/BoardMarkdown.hpp
    src/norca/view/BulkDialog.cpp
    src/norca/view/BulkDialog.hpp
    src/norca/view/StatusBoard.cpp
    src/norca/view/StatusBoard.hpp
    src/norca/view/TextEdit.cpp
    src/norca/view/TextEdit.hpp
    src/norca/view/Theme.cpp
    src/norca/view/Theme.hpp
    src/norca/view/Transcript.cpp
    src/norca/view/Transcript.hpp
    src/norca/view/WorkBoard.cpp
    src/norca/view/WorkBoard.hpp
)
target_link_libraries(orchestrator_view PUBLIC orchestrator_core core::tui_core)

# The guest's driver: the engine driven through the daemon world's host calls (guest/HostCalls.hpp), and the
# dashboard served in its tabs. Native too, so that its tests run against a fake host; the WebAssembly module adds
# the adapter to the generated bindings.
add_library(orchestrator_guest_driver STATIC
    src/norca/guest/Driver.cpp
    src/norca/guest/Driver.hpp
    src/norca/guest/GuestClock.hpp
    src/norca/guest/HostCalls.hpp
)
target_link_libraries(orchestrator_guest_driver PUBLIC orchestrator_core orchestrator_view)

# Prints the manifest the declared tables make: the module's custom section is generated from it, and a test
# compares it with the corpus. A host tool; never installed.
add_executable(orchestrator_manifest EXCLUDE_FROM_ALL tools/ManifestMain.cpp)
target_link_libraries(orchestrator_manifest PRIVATE orchestrator_core)

if(ORCHESTRATOR_TESTING)
    enable_testing()
    add_executable(orchestrator_test
        src/norca/core/test_main.cpp
        src/norca/core/ArgumentKinds_test.cpp
        src/norca/core/Automation_test.cpp
        src/norca/core/Commands_test.cpp
        src/norca/core/Config_test.cpp
        src/norca/core/Engine_test.cpp
        src/norca/core/Fixtures.hpp
        src/norca/core/HostOutput.hpp
        src/norca/core/FailureWords_test.cpp
        src/norca/core/Finished_test.cpp
        src/norca/core/GitHub_test.cpp
        src/norca/core/GitLab_test.cpp
        src/norca/core/HostPaths_test.cpp
        src/norca/core/Jira_test.cpp
        src/norca/core/JsonPrefix_test.cpp
        src/norca/core/Naming_test.cpp
        src/norca/core/NavKeys_test.cpp
        src/norca/core/OperationState_test.cpp
        src/norca/core/Permissions_test.cpp
        src/norca/core/Plugins_test.cpp
        src/norca/core/Prompt_test.cpp
        src/norca/core/QuickReplies_test.cpp
        src/norca/core/Provider_test.cpp
        src/norca/core/Reconcile_test.cpp
        src/norca/core/Record_test.cpp
        src/norca/core/Run_test.cpp
        src/norca/core/Sanitize_test.cpp
        src/norca/core/Stats_test.cpp
        src/norca/core/Timeline_test.cpp
        src/norca/core/Timestamps_test.cpp
        src/norca/core/Transcript_test.cpp
        src/norca/core/Utf8_test.cpp
        src/norca/core/UnmeasuredSources.hpp
        src/norca/core/Uuid_test.cpp
        src/norca/core/WorkItems_test.cpp
        src/norca/guest/Driver_test.cpp
        src/norca/view/Actions_test.cpp
        src/norca/view/Attention_test.cpp
        src/norca/view/BulkDialog_test.cpp
        src/norca/view/HitMap_test.cpp
        src/norca/view/Dashboard_test.cpp
        src/norca/view/DispatchForm_test.cpp
        src/norca/view/Keys_test.cpp
        src/norca/view/NavInput_test.cpp
        src/norca/view/Palette_test.cpp
        src/norca/view/RowMenu_test.cpp
        src/norca/view/Sections_test.cpp
        src/norca/view/StartDialog_test.cpp
        src/norca/view/TaskBox_test.cpp
        src/norca/view/BoardMarkdown_test.cpp
        src/norca/view/StatusBoard_test.cpp
        src/norca/view/TextEdit_test.cpp
        src/norca/view/Transcript_test.cpp
        src/norca/view/WorkBoard_test.cpp
        src/norca/view/ViewFixtures.cpp
        src/norca/view/ViewFixtures.hpp
    )
    # glaze: GitHub_test reads the projected fixtures generically, to check them against the declared filter.
    target_link_libraries(orchestrator_test PRIVATE orchestrator_guest_driver core::testing Catch2::Catch2 glaze::glaze)
    # Fixtures are read from the source tree: the manifest corpus Contour's host runs too, and the recorded
    # output of the tools the extension runs.
    target_compile_definitions(orchestrator_test PRIVATE
        ORCHESTRATOR_CONTRACT_DIR="${CMAKE_CURRENT_SOURCE_DIR}/contract"
        ORCHESTRATOR_TESTDATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/src/norca/core/testdata"
        ORCHESTRATOR_VIEW_TESTDATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/src/norca/view/testdata"
    )
    add_test(NAME orchestrator_test COMMAND orchestrator_test)
    set_tests_properties(orchestrator_test PROPERTIES LABELS daemon)

    # The manifest the module carries is the one the corpus holds, byte for byte: the tool's own output, not
    # just manifestText(), so that a line end the tool changes is caught too.
    add_dependencies(orchestrator_test orchestrator_manifest)
    add_test(NAME orchestrator_manifest_matches_corpus
             COMMAND ${CMAKE_COMMAND}
                     -DMANIFEST_TOOL=$<TARGET_FILE:orchestrator_manifest>
                     -DEXPECTED=${CMAKE_CURRENT_SOURCE_DIR}/contract/manifest-v2/valid/orchestrator.manifest
                     -DACTUAL=${CMAKE_CURRENT_BINARY_DIR}/orchestrator_manifest.out
                     -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/ManifestMatchesCorpus.cmake)
    set_tests_properties(orchestrator_manifest_matches_corpus PROPERTIES LABELS daemon)

    if(NOT WIN32)
        # Catch2's TEST_CASE expands __COUNTER__, which Clang flags as a C2y extension under -Werror.
        target_compile_options(orchestrator_test PRIVATE -Wno-c2y-extensions)
    endif()
endif()

# The WebAssembly module: the src/norca/guest project, built with the WASI C++ toolchain
# (cmake/NorcaWasiGuest.cmake) in a sub-build of its own, carrying the manifest the host tool generates as its
# custom section.
if(ORCHESTRATOR_GUEST)
    include(${CMAKE_CURRENT_LIST_DIR}/cmake/NorcaWasiGuest.cmake)
    set(_orchestrator_manifest_section "${CMAKE_CURRENT_BINARY_DIR}/guest/ManifestSection.cpp")
    add_custom_command(
        OUTPUT "${_orchestrator_manifest_section}"
        COMMAND ${CMAKE_COMMAND}
                -DMANIFEST_TOOL=$<TARGET_FILE:orchestrator_manifest>
                -DOUTPUT=${_orchestrator_manifest_section}
                -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/EmbedManifest.cmake
        DEPENDS orchestrator_manifest ${CMAKE_CURRENT_SOURCE_DIR}/cmake/EmbedManifest.cmake
        COMMENT "Generating the orchestrator guest's manifest section"
        VERBATIM)
    add_custom_target(orchestrator_manifest_section DEPENDS "${_orchestrator_manifest_section}")
    orchestrator_add_wasm_cxx_guest(NAME orchestrator
                                    SOURCE_DIR ${CMAKE_CURRENT_SOURCE_DIR}/src/norca/guest
                                    OUTPUT_VAR ORCHESTRATOR_WASM_MODULE
                                    CMAKE_ARGS "-DORCHESTRATOR_MANIFEST_SECTION_SOURCE=${_orchestrator_manifest_section}")
    add_dependencies(orchestrator_wasm_cxx orchestrator_manifest_section)
endif()
