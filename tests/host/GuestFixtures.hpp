// SPDX-License-Identifier: Apache-2.0
//
// What the cases that run norca's WebAssembly module against the host's own daemon services share: a
// DaemonExtensionRunner over declared processes answered from norca's recorded fixtures, a
// FileExtensionStore, a recording presence, and the rigs that time the module's largest callback and its
// dashboard's repaint.
#pragma once

#include <core/platform/Clock.hpp>
#include <core/platform/NativeFileSystem.hpp>
#include <core/platform/testing/InMemoryFileSystem.hpp>

#include <catch2/catch_message.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <expected>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <memory>
#include <optional>
#include <print>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

#include <vtbackend/screen/LocalTime.hpp>
#include <vtextension/CompiledExtension.hpp>
#include <vtextension/DaemonExtensionRunner.hpp>
#include <vtextension/DaemonInstance.hpp>
#include <vtextension/DaemonLimits.hpp>
#include <vtextension/DaemonWorld.hpp>
#include <vtextension/DeclaredProcesses.hpp>
#include <vtextension/Engine.hpp>
#include <vtextension/ExtensionStore.hpp>
#include <vtextension/FileExtensionStore.hpp>
#include <vtextension/IDaemonHostServices.hpp>
#include <vtextension/PaneService.hpp>
#include <vtextension/World.hpp>
#include <vtextension/testing/DaemonRunnerHarness.hpp>
#include <vtextension/testing/FakeDaemonHostServices.hpp>
#include <vtextension/testing/FakeDirectoryOpener.hpp>
#include <vtextension/testing/FakeFileLocker.hpp>
#include <vtextension/testing/FakeFileReadService.hpp>
#include <vtextension/testing/FixtureProcessRunner.hpp>
#include <vtextension/testing/GuestModuleCheck.hpp>
#include <vtextension/testing/GuestSlowdown.hpp>
#include <vtextension/testing/ManualScheduler.hpp>
#include <vtextension/testing/RunnerHarness.hpp>
#include <vtextension/testing/TestModules.hpp>
#include <vtextension/wasm/DefaultBackend.hpp>
#include <vtextension/wasm/WasmRuntime.hpp>
#include <vtpty/FileLocker.hpp>

namespace norca::hosttest
{

/// How many times longer the measured calls may take than the daemon's own 200 ms deadline. The interpreter
/// that runs the guest is Contour's WAMR, which the host-test tree builds with its own build type: in a Debug
/// tree (NORCA_TEST_UNOPTIMIZED_HOST) it is compiled without optimization (`-g` and BH_DEBUG, no -O), and
/// that is what the time goes to: the same calls, measured in a Release tree on the same machine, took 5.3
/// to 5.5 times less (the callback delivering 100 pull requests and four runs: 36 ms against 190 ms; opening
/// the start dialog: 12 ms against 65 ms; reading and drawing the 64 KiB board: 91 ms against well over 400
/// ms). The guest module is -Os in both. The deadline therefore means what the daemon's does in a Release
/// tree, and is stretched by 6, a little over that ratio, in a Debug one: it still catches a call that grows
/// by an order of magnitude.
#ifdef NORCA_TEST_UNOPTIMIZED_HOST
inline constexpr auto MeasureSlowdown = 6;
#else
inline constexpr auto MeasureSlowdown = 1;
#endif

/// @return The daemon world's limits, their call deadline stretched by MeasureSlowdown.
[[nodiscard]] inline vtextension::ExtensionLimits measuredLimits()
{
    auto limits = vtextension::daemonWorldLimits();
    limits.callDeadline *= MeasureSlowdown;
    return limits;
}

using namespace std::string_view_literals;
using namespace vtextension;
using core::platform::testing::InMemoryFileSystem;
using vtextension::testing::FakeDirectoryOpener;
using vtextension::testing::FakeFileLocker;
using vtextension::testing::FakeFileReadService;
using vtextension::testing::FixtureProcessRunner;
using vtextension::testing::InMemoryGrantStore;
using vtextension::testing::ManualScheduler;
using vtextension::testing::RecordingPresence;
using vtextension::testing::RetirementCollector;

constexpr auto WorktreeRoot = "/home/u/worktrees"sv;
constexpr auto RepoPath = "/home/u/projects/contour"sv;
constexpr auto HostId = "norca@test"sv;
constexpr auto GrantDigest = "test-digest"sv;
constexpr auto StoreDirectory = "/state/extensions/norca/store"sv;

/// Norca's configuration: one repository, with the issues assigned to the user.
constexpr auto NorcaConfig = R"({ "worktree_root": "~/worktrees", "models": ["opus", "sonnet"],
  "repos": [ { "name": "contour", "path": "~/projects/contour", "forge": "github",
               "issues": [ { "source": "forge", "query": "assignee:@me" } ] } ],
  "tasks": [
    { "id": "fix_ci", "key": "f", "label": "fix CI", "applies_to": "pr", "model": "sonnet",
      "prompt": "/contour-workflows:fix-ci {url}" } ] })"sv;

[[nodiscard]] inline std::vector<ResolvedRoot> norcaRoots()
{
    return { ResolvedRoot { .label = "worktrees", .paths = { std::string(WorktreeRoot) } },
             ResolvedRoot { .label = "repos", .paths = { std::string(RepoPath) } } };
}

[[nodiscard]] inline std::vector<std::byte> norcaModule()
{
    return vtextension::testing::readModuleFile(NORCA_TEST_WASM);
}

/// norca run by a DaemonExtensionRunner on a ManualScheduler, its processes declared over a
/// FixtureProcessRunner, its store a FileExtensionStore in memory. The processes and the store outlive the
/// runner, as the daemon's do.
class GuestRig
{
  public:
    GuestRig()
    {
        for (auto const path: { WorktreeRoot, RepoPath })
            directories.add(std::string(path));
        grants.record(HostId, GrantDigest, GrantState::Granted);
        auto store = FileExtensionStore::open(
            fileSystem, locker, std::filesystem::path(StoreDirectory), StoreLimits {});
        REQUIRE(store.has_value());
        _store.emplace(std::move(*store));
    }

    GuestRig(GuestRig const&) = delete;
    GuestRig(GuestRig&&) = delete;
    GuestRig& operator=(GuestRig const&) = delete;
    GuestRig& operator=(GuestRig&&) = delete;

    ~GuestRig()
    {
        stopRunner();
        _processes.reset();
    }

    /// Makes a runner on an engine of its own and runs its load.
    void startRunner()
    {
        auto engine = Engine::create(*backend, World::Daemon, daemonWorldLimits());
        REQUIRE(engine.has_value());
        threadGuard.reset();
        auto entered = backend->enterThread();
        REQUIRE(entered.has_value());
        threadGuard = std::move(*entered);
        auto compiled = CompiledExtension::load(**engine, wasm::ModuleIdentity {}, norcaModule(), nullptr);
        REQUIRE(compiled.has_value());
        if (!_processes)
            makeProcesses(**compiled);
        _runner = std::make_unique<DaemonExtensionRunner>(
            std::move(*engine),
            std::move(*compiled),
            DaemonRunnerConfig { .name = "norca",
                                 .configJson = std::string(NorcaConfig),
                                 .roots = norcaRoots(),
                                 .home = "/home/u" },
            DaemonServices {
                .processes = *_processes,
                .store = *_store,
                .presence = presence,
                .tabs = tabs,
                .files = files,
                .panes = panes,
                .scheduler = scheduler,
                .wallClock = wallClock,
                .localTime = localTime,
                .retirement = retirement,
                .onLog = [this](std::string_view /*name*/, LogLevel level, std::string_view message) {
                    logged.emplace_back(level, std::string(message));
                } });
        scheduler.runPending();
    }

    /// Destroys the runner, runs its last job, and releases what it retired.
    void stopRunner()
    {
        _runner.reset();
        scheduler.runPending();
        std::ignore = retirement.take();
    }

    /// Answers every waiting process @p holdBack does not hold back, and every process they start, until
    /// none is left to answer; each answer's `procs` hint is served as it comes.
    void pollUntilIdle(FixtureProcessRunner::HoldBack const& holdBack = {})
    {
        for ([[maybe_unused]] auto const _: std::views::iota(0, 64))
        {
            scheduler.runPending();
            if (processRunner.answerWaiting(holdBack) == 0)
                return;
        }
        FAIL("norca kept starting processes");
    }

    [[nodiscard]] DaemonExtensionRunner const& runner() const
    {
        REQUIRE(_runner != nullptr);
        return *_runner;
    }

    /// @return The short text of the latest summary published.
    [[nodiscard]] std::string lastShortText() const
    {
        auto const published = presence.published();
        REQUIRE_FALSE(published.empty());
        return published.back().shortText;
    }

    FixtureProcessRunner processRunner { NORCA_TEST_TESTDATA };
    FakeDirectoryOpener directories;
    InMemoryGrantStore grants;
    InMemoryFileSystem fileSystem;
    FakeFileLocker locker;
    RecordingPresence presence;
    UnservedTabs tabs;         ///< This guest serves no tab here: its tab imports answer not-supported-yet.
    FakeFileReadService files; ///< It reads no file here: `file-read` answers not-supported-yet.
    UnservedPanes panes;       ///< It opens no pane here: the pane imports answer not-supported-yet.
    std::unique_ptr<wasm::IWasmBackend> backend = wasm::makeDefaultBackend(wasm::BackendConfig {});
    /// This thread, prepared for the backend once an engine has brought its runtime up: the runner creates
    /// its instance on the thread that makes it.
    std::unique_ptr<wasm::IThreadGuard> threadGuard;
    ManualScheduler scheduler { *backend };
    core::platform::ManualWallClock wallClock { std::chrono::system_clock::time_point {
        std::chrono::hours { 500'000 } } };
    vtbackend::LocalTimeConverter localTime { &vtbackend::systemLocalTime };
    RetirementCollector retirement;
    std::vector<std::pair<LogLevel, std::string>> logged; ///< Every message the extension logged.

  private:
    void makeProcesses(CompiledExtension const& compiled)
    {
        REQUIRE(compiled.manifest().has_value());
        auto processes = DeclaredProcesses::create(
            DeclaredProcessesConfig { .manifest = *compiled.manifest(),
                                      .roots = norcaRoots(),
                                      .inheritedEnvironment = { "PATH=/usr/bin" },
                                      .hostId = std::string(HostId),
                                      .grantDigest = std::string(GrantDigest) },
            DeclaredProcessesServices {
                .runner = processRunner, .directories = directories, .grants = grants, .onFinished = [this] {
                    if (_runner)
                        _runner->hint(DaemonHint::Procs);
                } });
        REQUIRE(processes.has_value());
        _processes = std::move(*processes);
    }

    std::optional<FileExtensionStore> _store;
    std::unique_ptr<DeclaredProcesses> _processes;
    std::unique_ptr<DaemonExtensionRunner> _runner; ///< Last: destroyed before what it reaches.
};

/// @return Whether @p argv runs `gh pr`: the pull request list.
[[nodiscard]] inline bool isPullRequestList(std::vector<std::string> const& argv)
{
    return argv.size() >= 2 && argv[0] == "gh" && argv[1] == "pr";
}

/// @return The short text a whole poll over the fixtures publishes.
[[nodiscard]] inline std::string summaryOfWholePoll()
{
    auto rig = GuestRig {};
    rig.startRunner();
    rig.pollUntilIdle();
    return rig.lastShortText();
}

// {{{ the measurement

/// The store the measured callback starts from (src/norca/core/testdata/store/, made by the
/// norca's own engine): its configuration, and runs that each wait for a call.
struct MeasuredSeed
{
    /// One stored run, and the call it waits for.
    struct Run
    {
        std::string key;     ///< Its store key.
        std::string tag;     ///< The tag of the call it waits for.
        std::string command; ///< That call's declared command.
        std::string value;   ///< Its stored value.
    };

    std::string configJson; ///< The configuration the runs were made with.
    std::vector<Run> runs;  ///< The runs.
};

/// @return @p line split at every tab.
[[nodiscard]] inline std::vector<std::string_view> fieldsOf(std::string_view line)
{
    auto fields = std::vector<std::string_view> {};
    for (auto const field: std::views::split(line, '\t'))
        fields.emplace_back(field.begin(), field.end());
    return fields;
}

[[nodiscard]] inline std::string readTestdata(std::string_view relativePath)
{
    auto file = std::ifstream(std::filesystem::path(NORCA_TEST_TESTDATA) / relativePath, std::ios::binary);
    REQUIRE(file);
    return { std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>() };
}

[[nodiscard]] inline MeasuredSeed measuredSeed()
{
    auto const text = readTestdata("store/runs-awaiting-worktree.tsv");
    auto seed = MeasuredSeed {};
    for (auto const line: std::views::split(std::string_view { text }, '\n'))
    {
        auto const fields = fieldsOf(std::string_view { line.begin(), line.end() });
        if (fields.size() == 2 && fields[0] == "config")
            seed.configJson = fields[1];
        else if (fields.size() == 5 && fields[0] == "run")
            seed.runs.push_back(MeasuredSeed::Run { .key = std::string(fields[1]),
                                                    .tag = std::string(fields[2]),
                                                    .command = std::string(fields[3]),
                                                    .value = std::string(fields[4]) });
    }
    REQUIRE_FALSE(seed.configJson.empty());
    REQUIRE_FALSE(seed.runs.empty());
    return seed;
}

/// What a measured guest reads once its dashboard asks: a transcript page and a status board.
struct MeasuredReads
{
    std::string transcriptPage = {}; ///< What `agent-transcript` prints at once; empty: it never finishes.
    std::string board = {};          ///< What `STATUS.md` holds; empty: no file is read.
};

/// The daemon world's served imports for one measured `update(procs)`: at `load`, the pull request list and
/// every seeded run's call run; before the update they all finish, the list with the 100 pull requests and
/// each call with exit 0. Store calls go to the store given, tab calls to the tabs given; a transcript or a
/// board is read as @p reads says.
class MeasuredServices final: public IDaemonHostServices
{
  public:
    MeasuredServices(std::string pullRequests,
                     std::span<MeasuredSeed::Run const> runs,
                     IExtensionStore& store,
                     IServedTabService& tabs,
                     MeasuredReads reads = {}):
        _tabs { tabs }, _store { store }, _reads { std::move(reads) }
    {
        _processes.push_back(Process {
            .handle = 1, .tag = "poll/contour/prs", .command = "gh-prs", .output = std::move(pullRequests) });
        for (auto const& run: runs)
            _processes.push_back(Process { .handle = static_cast<uint32_t>(_processes.size() + 1),
                                           .tag = run.tag,
                                           .command = run.command,
                                           .output = {} });
    }

    /// Every process finishes.
    void finish()
    {
        for (auto& process: _processes)
            process.state = finished(process.output);
    }

    /// @return The store writes since the last call, which starts the count again.
    [[nodiscard]] std::size_t takeStoreWrites() noexcept { return std::exchange(_storeWrites, 0); }

    void log(LogLevel /*level*/, std::string_view /*message*/) override {}
    void wake(std::chrono::milliseconds /*after*/) override {}
    [[nodiscard]] ClockReading now() override
    {
        return ClockReading { .monotonicMs = 1'000, .wallMs = 1'794'582'527'000 };
    }

    [[nodiscard]] std::expected<uint32_t, HostError> procStart(std::string_view command,
                                                               ConfigMap const& /*args*/,
                                                               std::string_view /*cwd*/,
                                                               std::string_view tag) override
    {
        auto const handle = static_cast<uint32_t>(1'000 + ++_started);
        // A transcript page asked for is printed at once, and listed finished.
        if (command == "agent-transcript" && !_reads.transcriptPage.empty())
        {
            ++_transcriptReads;
            _processes.push_back(Process { .handle = handle,
                                           .tag = std::string(tag),
                                           .command = std::string(command),
                                           .output = _reads.transcriptPage,
                                           .state = finished(_reads.transcriptPage) });
        }
        // The poll's own commands run, and are never listed: only the seeded calls answer.
        return handle;
    }

    /// Answers the reads @p reads names from now on: what a measurement starts to ask for after its setup.
    void serve(MeasuredReads reads) { _reads = std::move(reads); }

    /// @return How many transcript pages were asked for.
    [[nodiscard]] std::size_t transcriptReads() const noexcept { return _transcriptReads; }

    [[nodiscard]] std::expected<std::vector<ProcInfo>, HostError> procs() override
    {
        auto listed = std::vector<ProcInfo> {};
        for (auto const& process: _processes)
            listed.push_back(ProcInfo { .handle = process.handle,
                                        .tag = process.tag,
                                        .command = process.command,
                                        .state = process.state });
        return listed;
    }

    [[nodiscard]] std::expected<Chunk, HostError> procTake(uint32_t handle,
                                                           ProcStream stream,
                                                           uint32_t offset) override
    {
        auto const* const process = find(handle);
        if (process == nullptr)
            return std::unexpected(HostError::Gone);
        auto const text =
            stream == ProcStream::Stdout ? std::string_view { process->output } : std::string_view {};
        if (offset > text.size())
            return std::unexpected(HostError::BadArgument);
        auto const page = text.substr(offset, PageBytes);
        return Chunk { .bytes = ByteList(page.begin(), page.end()),
                       .remaining = static_cast<uint32_t>(text.size() - offset - page.size()) };
    }

    [[nodiscard]] std::expected<void, HostError> procRelease(uint32_t handle) override
    {
        if (std::erase_if(_processes, [&](Process const& process) { return process.handle == handle; }) == 0)
            return std::unexpected(HostError::Gone);
        return {};
    }

    [[nodiscard]] std::expected<std::optional<ByteList>, HostError> storeGet(std::string_view key) override
    {
        auto value = _store.get(key);
        if (!value)
            return std::unexpected(HostError::Gone);
        if (!*value)
            return std::nullopt;
        return ByteList((*value)->begin(), (*value)->end());
    }

    [[nodiscard]] std::expected<void, HostError> storeSet(std::string_view key,
                                                          std::span<uint8_t const> value) override
    {
        ++_storeWrites;
        return _store.set(key, std::string(value.begin(), value.end())).transform_error([](StoreError) {
            return HostError::Gone;
        });
    }

    [[nodiscard]] std::expected<void, HostError> storeRemove(std::string_view key) override
    {
        ++_storeWrites;
        return _store.remove(key).transform_error([](StoreError) { return HostError::Gone; });
    }

    [[nodiscard]] std::expected<std::vector<std::string>, HostError> storeKeys(
        std::string_view prefix) override
    {
        return _store.keys(prefix).transform_error([](StoreError) { return HostError::Gone; });
    }

    [[nodiscard]] std::expected<std::string, HostError> tabOpen(std::string_view scheme,
                                                                Origin origin) override
    {
        return _tabs.tabOpen(scheme, origin);
    }

    [[nodiscard]] std::expected<void, HostError> tabClose(std::string_view tab) override
    {
        return _tabs.tabClose(tab);
    }

    [[nodiscard]] std::expected<void, HostError> tabReveal(std::string_view tab, Origin origin) override
    {
        return _tabs.tabReveal(tab, origin);
    }

    [[nodiscard]] std::expected<void, HostError> urlOpen(std::string_view url, Origin origin) override
    {
        return _tabs.urlOpen(url, origin);
    }

    [[nodiscard]] std::expected<std::vector<TabInfo>, HostError> tabs() override { return _tabs.tabs(); }

    [[nodiscard]] std::expected<ByteList, HostError> tabRead(std::string_view tab) override
    {
        return _tabs.tabRead(tab);
    }

    [[nodiscard]] std::expected<void, HostError> tabWrite(std::string_view tab,
                                                          std::span<uint8_t const> bytes) override
    {
        return _tabs.tabWrite(tab, bytes);
    }

    [[nodiscard]] std::expected<std::vector<ActionInfo>, HostError> actionsTake() override
    {
        return _tabs.actionsTake();
    }

    [[nodiscard]] std::expected<void, HostError> summarySet(std::string_view /*shortText*/,
                                                            std::string_view /*detail*/) override
    {
        return {};
    }

    /// No pane is opened in a measurement: the pane imports answer as unserved ones would.
    [[nodiscard]] std::expected<std::string, HostError> paneOpen(
        std::string_view /*paneTemplate*/,
        ConfigMap const& /*args*/,
        std::string_view /*cwd*/,
        std::string_view /*title*/,
        std::string_view /*tag*/,
        std::optional<std::string_view> /*nearTab*/) override
    {
        return std::unexpected(HostError::NotSupportedYet);
    }

    [[nodiscard]] std::expected<void, HostError> paneClose(std::string_view /*pane*/) override
    {
        return std::unexpected(HostError::NotSupportedYet);
    }

    [[nodiscard]] std::expected<std::vector<PaneInfo>, HostError> panes() override
    {
        return std::unexpected(HostError::NotSupportedYet);
    }

    [[nodiscard]] std::expected<void, HostError> paneReveal(std::string_view /*pane*/,
                                                            Origin /*origin*/) override
    {
        return std::unexpected(HostError::NotSupportedYet);
    }

    [[nodiscard]] std::expected<void, HostError> paneSend(std::string_view /*pane*/,
                                                          std::string_view /*text*/) override
    {
        return std::unexpected(HostError::NotSupportedYet);
    }

    [[nodiscard]] std::expected<void, HostError> paneKey(std::string_view /*pane*/,
                                                         PaneKeyName /*key*/) override
    {
        return std::unexpected(HostError::NotSupportedYet);
    }

    /// A status board is read when one is served, written a minute before now; any other read answers as an
    /// unserved import would.
    [[nodiscard]] std::expected<FileContent, FileError> fileRead(std::string_view /*root*/,
                                                                 std::string_view path) override
    {
        if (_reads.board.empty() || !path.ends_with("STATUS.md"))
            return std::unexpected(FileError::NotSupportedYet);
        return FileContent { .bytes = ByteList(_reads.board.begin(), _reads.board.end()),
                             .modifiedUnixMs = now().wallMs - 60'000 };
    }

  private:
    /// @return A process's result: exited 0, having printed @p output.
    [[nodiscard]] static ProcResult finished(std::string_view output) noexcept
    {
        return ProcResult { .completion = ProcCompletion::Exited,
                            .exitCode = 0,
                            .stdoutBytes = static_cast<uint32_t>(output.size()),
                            .stdoutExtent = OutputExtent::Whole,
                            .stderrBytes = 0,
                            .stderrExtent = OutputExtent::Whole };
    }

    IServedTabService& _tabs;
    static constexpr auto PageBytes = std::size_t { 64 } * 1024;

    /// A process the guest has not released.
    struct Process
    {
        uint32_t handle = 0;
        std::string tag;
        std::string command;
        std::string output;               ///< Its standard output, once finished.
        ProcState state = ProcRunning {}; ///< Running until finish().
    };

    [[nodiscard]] Process const* find(uint32_t handle) const
    {
        auto const found = std::ranges::find(_processes, handle, &Process::handle);
        return found != _processes.end() ? &*found : nullptr;
    }

    IExtensionStore& _store;
    MeasuredReads _reads;
    std::vector<Process> _processes;
    uint32_t _started = 0;
    std::size_t _storeWrites = 0;
    std::size_t _transcriptReads = 0;
};

/// A store in memory: the callback without the disk.
class MemoryStore final: public IExtensionStore
{
  public:
    [[nodiscard]] std::expected<std::optional<std::string>, StoreError> get(
        std::string_view key) const override
    {
        auto const found = _values.find(key);
        if (found == _values.end())
            return std::nullopt;
        return found->second;
    }

    [[nodiscard]] std::expected<void, StoreError> set(std::string_view key, std::string_view value) override
    {
        _values.insert_or_assign(std::string(key), std::string(value));
        return {};
    }

    [[nodiscard]] std::expected<void, StoreError> remove(std::string_view key) override
    {
        if (auto const found = _values.find(key); found != _values.end())
            _values.erase(found);
        return {};
    }

    [[nodiscard]] std::expected<std::vector<std::string>, StoreError> keys(
        std::string_view prefix) const override
    {
        auto keys = std::vector<std::string> {};
        for (auto const& key: _values | std::views::keys)
            if (key.starts_with(prefix))
                keys.push_back(key);
        return keys;
    }

    [[nodiscard]] std::expected<bool, StoreError> isEmpty() const override { return _values.empty(); }

  private:
    std::map<std::string, std::string, std::less<>> _values;
};

/// The tabs the measured guest serves: the first one's size and input set by the test, every tab's output
/// counted together.
class MeasuredTab final: public IServedTabService
{
  public:
    TabInfo info {
        .tab = "tab-1", .scheme = "norca", .cols = 120, .rows = 40
    }; ///< The first tab tabs() lists.
    std::vector<TabInfo> alsoServed; ///< The tabs tabs() lists after it: other workspaces' dashboards.
    ByteList input;                  ///< What the next tabRead() answers.
    std::size_t written = 0;         ///< The bytes written to the tab.
    std::string frame;               ///< What was written since takeWritten().
    std::string taken;               ///< What the last takeWritten() took.
    std::string firstFrame;          ///< The first write, when it came.

    [[nodiscard]] std::expected<std::string, HostError> tabOpen(std::string_view /*scheme*/,
                                                                Origin /*origin*/) override
    {
        return info.tab;
    }

    [[nodiscard]] std::expected<void, HostError> tabClose(std::string_view /*tab*/) override { return {}; }

    [[nodiscard]] std::expected<void, HostError> tabReveal(std::string_view /*tab*/,
                                                           Origin /*origin*/) override
    {
        return {};
    }

    [[nodiscard]] std::expected<void, HostError> urlOpen(std::string_view /*url*/, Origin /*origin*/) override
    {
        return {};
    }

    [[nodiscard]] std::expected<std::vector<TabInfo>, HostError> tabs() override
    {
        auto listed = std::vector { info };
        listed.insert(listed.end(), alsoServed.begin(), alsoServed.end());
        return listed;
    }

    [[nodiscard]] std::expected<ByteList, HostError> tabRead(std::string_view /*tab*/) override
    {
        return std::exchange(input, {});
    }

    [[nodiscard]] std::expected<void, HostError> tabWrite(std::string_view /*tab*/,
                                                          std::span<uint8_t const> bytes) override
    {
        if (written == 0)
            firstFrame.assign(bytes.begin(), bytes.end());
        written += bytes.size();
        frame.append(bytes.begin(), bytes.end());
        return {};
    }

    [[nodiscard]] std::expected<std::vector<ActionInfo>, HostError> actionsTake() override { return {}; }

    /// Types @p text into the tab, as one chunk.
    void type(std::string_view text) { input.assign(text.begin(), text.end()); }

    /// @return The bytes written since the last call.
    [[nodiscard]] std::size_t takeWritten()
    {
        taken = std::exchange(frame, {});
        return std::exchange(written, 0);
    }
};

/// @return @p written without its control sequences (`ESC [ ... final`, `ESC ? ...`): the text a tab's bytes
/// put
///         on the screen, as far as the diff of the frame writes it.
[[nodiscard]] inline std::string textOf(std::string_view written)
{
    auto text = std::string {};
    for (auto at = std::size_t { 0 }; at < written.size(); ++at)
    {
        if (written[at] != '\x1b')
        {
            text += written[at];
            continue;
        }
        // CSI: parameters and intermediates up to a final byte in 0x40..0x7e.
        for (at += 2; at < written.size() && (written[at] < '@' || written[at] > '~'); ++at)
            ;
    }
    return text;
}

/// Min, median and max of a series of durations.
struct Spread
{
    std::chrono::microseconds min {};
    std::chrono::microseconds median {};
    std::chrono::microseconds max {};
};

[[nodiscard]] inline Spread spreadOf(std::vector<std::chrono::microseconds> samples)
{
    std::ranges::sort(samples);
    return Spread { .min = samples.front(), .median = samples[samples.size() / 2], .max = samples.back() };
}

/// @return What `findmnt -no FSTYPE -T` says of @p directory: its filesystem's type.
[[nodiscard]] inline std::string fileSystemTypeOf(std::filesystem::path const& directory)
{
// findmnt is util-linux, absent on macOS and Windows; the value is only printed beside a benchmark.
#ifdef __linux__
    auto const command = std::format("findmnt -no FSTYPE -T '{}'", directory.string());
    auto* pipe = ::popen(command.c_str(), "r");
    if (pipe == nullptr)
        return "unknown";
    auto output = std::string {};
    auto buffer = std::array<char, 256> {};
    while (::fgets(buffer.data(), static_cast<int>(buffer.size()), pipe) != nullptr)
        output += buffer.data();
    std::ignore = ::pclose(pipe);
    while (!output.empty() && (output.back() == '\n' || output.back() == ' '))
        output.pop_back();
    return output.empty() ? std::string("unknown") : output;
#else
    std::ignore = directory;
    return "unknown";
#endif
}

/// What one series of measured callbacks took, and wrote.
struct Measured
{
    Spread spread;               ///< How long the callbacks took.
    std::size_t storeWrites = 0; ///< The durable writes the callbacks made, together.
};

/// How many callbacks a series times.
constexpr auto MeasuredRounds = 20;

/// Times MeasuredRounds `update(procs)` calls, each in a fresh instance over a freshly seeded @p store,
/// delivering the projected 100 pull requests and every seeded run's call; the seeding and the `load` are
/// outside the timed span. With @p servedTab, each callback must end with the tab's repaint; without, the
/// guest serves no tab, as a host that serves none answers.
[[nodiscard]] inline Measured measureLargestCallback(IExtensionStore& store,
                                                     MeasuredSeed const& seed,
                                                     MeasuredTab* servedTab)
{
    auto unserved = UnservedTabs {};
    auto& tabs = servedTab != nullptr ? static_cast<IServedTabService&>(*servedTab) : unserved;
    auto const backend = wasm::makeDefaultBackend(wasm::BackendConfig {});
    auto const limits = measuredLimits();
    auto const engine = Engine::create(*backend, World::Daemon, limits);
    REQUIRE(engine.has_value());
    auto const guard = backend->enterThread();
    REQUIRE(guard.has_value());
    auto const compiled = CompiledExtension::load(**engine, wasm::ModuleIdentity {}, norcaModule(), nullptr);
    REQUIRE(compiled.has_value());
    auto const pullRequests = readTestdata("github/prs-100.json");
    auto const info = DaemonHostInfo { .roots = norcaRoots(), .home = "/home/u", .utcOffsetMinutes = 0 };

    auto measured = Measured {};
    auto samples = std::vector<std::chrono::microseconds> {};
    for ([[maybe_unused]] auto const _: std::views::iota(0, MeasuredRounds))
    {
        auto const keys = store.keys("");
        REQUIRE(keys.has_value());
        for (auto const& key: *keys)
            REQUIRE(store.remove(key).has_value());
        for (auto const& run: seed.runs)
            REQUIRE(store.set(run.key, run.value).has_value());

        auto services = MeasuredServices { pullRequests, seed.runs, store, tabs };
        auto instance = DaemonInstance::create(*compiled, services, **engine, limits);
        REQUIRE(instance.has_value());
        REQUIRE((*instance)->load(seed.configJson, info).has_value());
        services.finish();
        std::ignore = services.takeStoreWrites();
        if (servedTab != nullptr)
            std::ignore = servedTab->takeWritten();
        auto const started = std::chrono::steady_clock::now();
        auto const updated = (*instance)->update(DaemonHint::Procs);
        auto const elapsed = std::chrono::steady_clock::now() - started;
        CAPTURE(std::chrono::duration_cast<std::chrono::milliseconds>(elapsed),
                updated ? -1 : static_cast<int>(updated.error()));
        REQUIRE(updated.has_value());
        if (servedTab != nullptr)
            REQUIRE(servedTab->takeWritten() > 0);
        samples.push_back(std::chrono::duration_cast<std::chrono::microseconds>(elapsed));
        measured.storeWrites += services.takeStoreWrites();
    }
    measured.spread = spreadOf(std::move(samples));
    return measured;
}

/// @return @p made, which must hold a value.
template <typename T>
[[nodiscard]] T required(std::expected<T, ExtensionError> made)
{
    REQUIRE(made.has_value());
    return std::move(*made);
}

/// norca loaded over a MeasuredTab, the pull requests and the seeded runs' calls taken in.
class RepaintRig
{
  public:
    /// @param seed The configuration and the runs taken in.
    /// @param pullRequestsFixture The pull requests listed.
    /// @param limits The guest's limits: the daemon world's as measuredLimits() stretches them, which a
    /// measurement times against.
    /// @param reads What a transcript read and a board read answer.
    explicit RepaintRig(MeasuredSeed const& seed,
                        std::string_view pullRequestsFixture = "github/prs-100.json",
                        ExtensionLimits limits = measuredLimits(),
                        MeasuredReads reads = {}):
        _limits { limits },
        _backend { wasm::makeDefaultBackend(wasm::BackendConfig {}) },
        _engine { required(Engine::create(*_backend, World::Daemon, _limits)) },
        _threadGuard { required(_backend->enterThread()) },
        _compiled { required(
            CompiledExtension::load(*_engine, wasm::ModuleIdentity {}, norcaModule(), nullptr)) },
        _services { readTestdata(pullRequestsFixture), seed.runs, _store, tab, std::move(reads) },
        _instance { required(DaemonInstance::create(_compiled, _services, *_engine, _limits)) }
    {
        for (auto const& run: seed.runs)
            REQUIRE(_store.set(run.key, run.value).has_value());
        REQUIRE(_instance
                    ->load(seed.configJson,
                           DaemonHostInfo { .roots = norcaRoots(), .home = "/home/u", .utcOffsetMinutes = 0 })
                    .has_value());
        _services.finish();
        auto const started = std::chrono::steady_clock::now();
        auto const settled = _instance->update(DaemonHint::Procs);
        CAPTURE(
            std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - started),
            _limits.callDeadline,
            settled ? std::string_view { "ok" } : errorText(settled.error()));
        REQUIRE(settled.has_value());
    }

    /// Times one `update(hint)`; the tab must have been drawn by it.
    [[nodiscard]] std::chrono::microseconds timed(DaemonHint hint)
    {
        std::ignore = tab.takeWritten();
        auto const started = std::chrono::steady_clock::now();
        auto const updated = _instance->update(hint);
        auto const elapsed = std::chrono::steady_clock::now() - started;
        CAPTURE(std::chrono::duration_cast<std::chrono::milliseconds>(elapsed),
                updated ? -1 : static_cast<int>(updated.error()));
        REQUIRE(updated.has_value());
        REQUIRE(tab.takeWritten() > 0);
        return std::chrono::duration_cast<std::chrono::microseconds>(elapsed);
    }

    /// Times one `update(hint)`, which need not draw. What it wrote is in tab.taken.
    [[nodiscard]] std::chrono::microseconds timedAny(DaemonHint hint)
    {
        std::ignore = tab.takeWritten();
        auto const started = std::chrono::steady_clock::now();
        auto const updated = _instance->update(hint);
        auto const elapsed = std::chrono::steady_clock::now() - started;
        CAPTURE(std::chrono::duration_cast<std::chrono::milliseconds>(elapsed),
                updated ? -1 : static_cast<int>(updated.error()));
        REQUIRE(updated.has_value());
        std::ignore = tab.takeWritten();
        return std::chrono::duration_cast<std::chrono::microseconds>(elapsed);
    }

    /// Runs one `update(hint)` untimed.
    void update(DaemonHint hint)
    {
        auto const started = std::chrono::steady_clock::now();
        auto const updated = _instance->update(hint);
        auto const elapsed = std::chrono::steady_clock::now() - started;
        CAPTURE(hint,
                std::chrono::duration_cast<std::chrono::milliseconds>(elapsed),
                updated ? std::string_view { "ok" } : errorText(updated.error()));
        REQUIRE(updated.has_value());
    }

    /// Answers the reads @p reads names from now on: the rig's setup runs without them, since the Fleet's
    /// Board tab reads the board on its own, and a measurement times what it asks for itself.
    void serve(MeasuredReads reads) { _services.serve(std::move(reads)); }

    /// @return How many transcript pages the guest asked for.
    [[nodiscard]] std::size_t transcriptReads() const noexcept { return _services.transcriptReads(); }

    MeasuredTab tab; ///< The tab it serves.

  private:
    ExtensionLimits _limits;
    MemoryStore _store;
    std::unique_ptr<wasm::IWasmBackend> _backend;
    std::shared_ptr<Engine> _engine;
    std::unique_ptr<wasm::IThreadGuard> _threadGuard; ///< This thread, prepared for the backend.
    std::shared_ptr<CompiledExtension> _compiled;
    MeasuredServices _services;
    std::unique_ptr<DaemonInstance> _instance;
};

/// The escape sequence of the down-arrow key, as a terminal sends it.
constexpr auto DownKey = "\x1b[B"sv;
/// The escape sequence of the up-arrow key.
constexpr auto UpKey = "\x1b[A"sv;
/// How many keys the multi-key chunk carries: a paste-speed burst, or a key held down.
constexpr auto KeysPerChunk = 50;

/// @return @p key, @p count times over.
[[nodiscard]] inline std::string repeated(std::string_view key, int count)
{
    auto text = std::string {};
    for ([[maybe_unused]] auto const _: std::views::iota(0, count))
        text += key;
    return text;
}

// }}}

} // namespace norca::hosttest
