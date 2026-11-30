# SPDX-License-Identifier: Apache-2.0
#
# Contour's CMAKE_PROJECT_contour_INCLUDE (cmake/HostTests.cmake): norca's host tests join Contour's top-level
# project. They are added once Contour's own directories are, at the end of its top-level CMakeLists.txt, so
# that vthost, vtextension and the test support they link exist.
# The path is expanded here: a deferred call is evaluated where Contour's CMakeLists.txt ends, not in this file.
cmake_language(EVAL CODE "
    cmake_language(DEFER DIRECTORY [[${CMAKE_SOURCE_DIR}]] CALL include [[${CMAKE_CURRENT_LIST_DIR}/NorcaHostTest.cmake]])")
