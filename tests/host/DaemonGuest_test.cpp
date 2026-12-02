// SPDX-License-Identifier: Apache-2.0
//
// The module norca built, run by a DaemonExtensionRunner over declared processes answered from its recorded
// fixtures: it polls, and publishes its summary.

#include <host/GuestFixtures.hpp>

using namespace norca::hosttest;
using namespace vtextension;
using namespace std::string_view_literals;

TEST_CASE("DaemonGuest: it polls and publishes its summary", "[daemon][guest][norca]")
{
    auto rig = GuestRig {};
    rig.startRunner();
    rig.pollUntilIdle();

    auto const shortText = rig.lastShortText();
    CHECK(shortText.starts_with("⬢ agents"));
    CHECK(rig.processRunner.startsOf("gh", "pr") == 1);
    CHECK(rig.processRunner.startsOf("gh", "auth") == 1);
    CHECK(rig.processRunner.waiting() == 0);
    CHECK(rig.runner().status().state == DaemonRunnerState::Running);
    CHECK_FALSE(rig.runner().status().lastFault.has_value());
    CHECK(std::ranges::none_of(rig.logged, [](auto const& entry) { return entry.first == LogLevel::Error; }));
}

TEST_CASE("DaemonGuest: norca is a well-formed daemon module", "[daemon][guest][norca]")
{
    auto const module = norcaModule();
    CHECK(vtextension::testing::daemonGuestModuleProblems(module).empty());

    auto const backend = wasm::makeDefaultBackend(wasm::BackendConfig {});
    auto const limits = daemonWorldLimits();
    auto const engine = Engine::create(*backend, World::Daemon, limits);
    REQUIRE(engine.has_value());
    auto const guard = backend->enterThread();
    REQUIRE(guard.has_value());
    auto const compiled = CompiledExtension::load(**engine, wasm::ModuleIdentity {}, module, nullptr);
    REQUIRE(compiled.has_value());
    REQUIRE((*compiled)->manifest().has_value());
    CHECK((*compiled)->manifest()->name == "norca");

    auto services = vtextension::testing::FakeDaemonHostServices {};
    services.clock = ClockReading { .monotonicMs = 1'000, .wallMs = 1'794'582'527'000 };
    auto const instance = DaemonInstance::create(*compiled, services, **engine, limits);
    REQUIRE(instance.has_value());
    REQUIRE((*instance)
                ->load(NorcaConfig, DaemonHostInfo { .roots = norcaRoots(), .home = "/home/u" })
                .has_value());
    // It read the store and the processes, and started its first poll.
    CHECK(std::ranges::contains(services.calls, DaemonImport::StoreKeys));
    CHECK(std::ranges::contains(services.calls, DaemonImport::Procs));
    CHECK(std::ranges::contains(
        services.procStarts, "gh-auth"sv, &vtextension::testing::ProcStartCall::command));
}
