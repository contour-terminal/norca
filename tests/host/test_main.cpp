// SPDX-License-Identifier: Apache-2.0
#include <core/testing/SuppressWindowsDialogs.hpp>

#include <vtpty/SpawnTrampoline.hpp>

#define CATCH_CONFIG_RUNNER
#include <catch2/catch_session.hpp>

int main(int argc, char const* argv[])
{
    // First of all: a trampoline invocation runs as nothing but the trampoline. @see SpawnTrampoline.hpp.
    vtpty::runSpawnTrampolineIfRequested(argc, argv);

    core::testing::suppressWindowsDialogs();

    return Catch::Session().run(argc, argv);
}
