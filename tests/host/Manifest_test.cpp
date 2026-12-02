// SPDX-License-Identifier: Apache-2.0
//
// The module norca built declares what it is: its manifest's name and the commands it declares, read from the
// module through the real runtime and loaded in the daemon world its manifest places it in.
#include <catch2/catch_test_macros.hpp>

#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <vtextension/CompiledExtension.hpp>
#include <vtextension/DaemonInstance.hpp>
#include <vtextension/DaemonLimits.hpp>
#include <vtextension/Engine.hpp>
#include <vtextension/Manifest.hpp>
#include <vtextension/World.hpp>
#include <vtextension/testing/FakeDaemonHostServices.hpp>
#include <vtextension/testing/TestModules.hpp>
#include <vtextension/wasm/DefaultBackend.hpp>

using namespace vtextension;

namespace
{

/// The commands norca's manifest declares, in order.
[[nodiscard]] std::vector<std::string_view> declaredCommands()
{
    return { "gh-auth",
             "gh-default-branch",
             "gh-prs",
             "gh-issues",
             "git-fetch",
             "git-worktree-add",
             "git-worktree-add-branch",
             "git-worktree-list",
             "gh-pr-checkout",
             "git-common-dir",
             "git-status",
             "git-head-reachable",
             "git-operation-state",
             "git-index-flags",
             "git-clean",
             "git-worktree-remove",
             "git-worktree-remove-inside",
             "agent-setup-check",
             "claude-plugins",
             "claude-marketplace-add",
             "claude-plugin-install",
             "agent-transcript",
             "agent-record",
             "agent-stats",
             "glab-auth",
             "glab-default-branch",
             "glab-mrs",
             "glab-pipelines",
             "glab-failed-jobs",
             "glab-issues",
             "glab-mr-checkout",
             "acli-auth",
             "acli-issues" };
}

} // namespace

TEST_CASE("Bundled: every module declares what it is", "[daemon][guest][manifest]")
{
    auto const backend = vtextension::wasm::makeDefaultBackend(vtextension::wasm::BackendConfig {});
    auto engine = Engine::create(*backend, World::Daemon, daemonWorldLimits());
    REQUIRE(engine.has_value());
    auto const guard = backend->enterThread();
    REQUIRE(guard.has_value());
    auto compiled = CompiledExtension::load(**engine,
                                            vtextension::wasm::ModuleIdentity {},
                                            vtextension::testing::readModuleFile(NORCA_TEST_WASM),
                                            nullptr);
    REQUIRE(compiled.has_value());
    auto const& manifest = (*compiled)->manifest();
    REQUIRE(manifest.has_value());
    CHECK(manifest->name == "norca");
    CHECK(manifest->placement == ManifestPlacement::Daemon);
    auto names = std::vector<std::string_view> {};
    for (auto const& command: manifest->commands)
        names.emplace_back(command.name);
    CHECK(names == declaredCommands());
}

TEST_CASE("Bundled: norca loads with the linked runtime", "[daemon][guest][manifest]")
{
    // The guest is built with bulk-memory, sign-extension and saturating conversion; a runtime without them
    // refuses it here, at load, which is why a build with the guest links the bundled WAMR.
    auto const backend = vtextension::wasm::makeDefaultBackend(vtextension::wasm::BackendConfig {});
    auto const limits = daemonWorldLimits();
    auto const engine = Engine::create(*backend, World::Daemon, limits);
    REQUIRE(engine.has_value());
    auto const guard = backend->enterThread();
    REQUIRE(guard.has_value());
    auto const compiled = CompiledExtension::load(**engine,
                                                  vtextension::wasm::ModuleIdentity {},
                                                  vtextension::testing::readModuleFile(NORCA_TEST_WASM),
                                                  nullptr);
    REQUIRE(compiled.has_value());
    REQUIRE((*compiled)->manifest().has_value());
    CHECK((*compiled)->manifest()->placement == ManifestPlacement::Daemon);

    auto services = vtextension::testing::FakeDaemonHostServices {};
    auto const made = DaemonInstance::create(*compiled, services, **engine, limits);
    CHECK(made.has_value());
}
