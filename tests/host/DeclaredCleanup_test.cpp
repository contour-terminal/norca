// SPDX-License-Identifier: Apache-2.0
//
// norca's declared commands run through DeclaredProcesses on the native runner and directory opener, as the
// daemon runs them, over a sandbox git sees none of the user's configuration in (GitSandbox): the environment
// each one gets. The cleanup commands run in a worktree an agent controlled, and must not read what it wrote
// (GIT_ATTR_SOURCE, core.attributesFile); every other command, the `gh`, `glab`, `acli` and `claude` ones
// among them, must run without that environment. Commands and roots come from norca's manifest, the corpus
// Contour's host conforms to too (contract/manifest-v2).
#include <core/Environment.hpp>
#include <core/platform/NativeFileSystem.hpp>

#include <catch2/catch_message.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <charconv>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <format>
#include <fstream>
#include <memory>
#include <mutex>
#include <optional>
#include <ranges>
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <vtextension/CommandPolicy.hpp>
#include <vtextension/DaemonWorld.hpp>
#include <vtextension/DeclaredProcesses.hpp>
#include <vtextension/Manifest.hpp>
#include <vtextension/ProcessService.hpp>
#include <vtextension/RootPointer.hpp>
#include <vtextension/testing/FakeGrantStore.hpp>
#include <vtextension/testing/GitSandbox.hpp>
#include <vtpty/PathStyle.hpp>

using namespace std::string_view_literals;
using namespace vtextension;
using vtextension::testing::FakeGrantStore;
using vtextension::testing::GitEnvironment;
using vtextension::testing::GitSandbox;
using vtextension::testing::GitSandboxError;

namespace
{

/// @return norca's manifest, parsed from the conformance corpus; the case fails without it.
[[nodiscard]] Manifest norcaManifest()
{
    auto file = std::ifstream(std::filesystem::path { NORCA_TEST_CONTRACT_DIR } / "manifest-v2" / "valid"
                                  / "norca.manifest",
                              std::ios::binary);
    REQUIRE(file);
    auto text = std::ostringstream {};
    text << file.rdbuf();
    auto manifest = parseManifestText(std::move(text).str());
    REQUIRE(manifest.has_value());
    return std::move(*manifest);
}

/// What the host calls the installation under test, and the digest it is granted for.
constexpr auto HostId = "norca@sandbox"sv;
constexpr auto GrantDigest = "sandbox"sv;

/// git's empty tree: the attribute source the cleanup commands read `.gitattributes` from.
constexpr auto EmptyTree = "4b825dc642cb6eb9a060e54bf8d69288fbee4904"sv;

/// The commands run in a worktree an agent controlled, before anything of it is removed.
constexpr auto CleanupCommands = std::array {
    "git-common-dir"sv,      "git-index-flags"sv, "git-status"sv,          "git-head-reachable"sv,
    "git-operation-state"sv, "git-clean"sv,       "git-worktree-remove"sv, "git-worktree-remove-inside"sv,
};

/// Commands that run in a repository or a worktree norca is setting up, not tearing down.
constexpr auto SetupCommands = std::array {
    "git-worktree-add"sv,
    "git-worktree-add-branch"sv,
    "gh-pr-checkout"sv,
    "git-fetch"sv,
};

/// A sandbox, or the case skipped with the reason when this machine cannot have one.
[[nodiscard]] std::unique_ptr<GitSandbox> sandboxOrSkip()
{
    auto made = GitSandbox::create(core::LiveEnvironment {});
    if (!made && made.error() == GitSandboxError::GitNotFound)
        SKIP("git not found on PATH");
    if (!made && made.error() == GitSandboxError::Unsupported)
        SKIP("this platform has no directory handles");
    REQUIRE(made.has_value());
    return std::move(*made);
}

[[nodiscard]] std::optional<std::string_view> valueOf(GitEnvironment const& environment,
                                                      std::string_view name)
{
    auto const entry = std::ranges::find(environment, name, &GitEnvironment::value_type::first);
    if (entry == environment.end())
        return std::nullopt;
    return entry->second;
}

/// @return The `GIT_CONFIG_KEY_n`/`GIT_CONFIG_VALUE_n` pairs `GIT_CONFIG_COUNT` makes git read.
[[nodiscard]] std::vector<std::pair<std::string_view, std::string_view>> configPairsOf(
    GitEnvironment const& environment)
{
    auto pairs = std::vector<std::pair<std::string_view, std::string_view>> {};
    auto const countText = valueOf(environment, "GIT_CONFIG_COUNT").value_or("0");
    auto count = std::size_t { 0 };
    REQUIRE(std::from_chars(countText.data(), countText.data() + countText.size(), count).ec == std::errc {});
    for (auto const index: std::views::iota(std::size_t { 0 }, count))
    {
        auto const key = valueOf(environment, std::format("GIT_CONFIG_KEY_{}", index));
        auto const value = valueOf(environment, std::format("GIT_CONFIG_VALUE_{}", index));
        REQUIRE(key.has_value());
        REQUIRE(value.has_value());
        pairs.emplace_back(*key, *value);
    }
    return pairs;
}

/// Wraps the sandbox's runner, keeping each spec's argv and environment. Only git is run: `gh` would reach
/// the network and `contour` the user's daemon, so their starts are recorded and answered ProgramNotFound.
class RecordingRunner final: public vtpty::IProcessRunner
{
  public:
    /// One start() the runner was asked for.
    struct Recorded
    {
        std::vector<std::string> argv; ///< The program and its arguments.
        GitEnvironment environment;    ///< The child's whole environment.
    };

    explicit RecordingRunner(vtpty::IProcessRunner& inner): _inner { inner } {}

    [[nodiscard]] std::expected<vtpty::ProcessToken, vtpty::ProcessStartError> start(
        vtpty::ProcessSpec spec, vtpty::CompletionHandler done) override
    {
        {
            auto const lock = std::scoped_lock { _mutex };
            _recorded.push_back(Recorded { .argv = spec.argv, .environment = spec.environment });
        }
        if (spec.argv.empty() || spec.argv.front() != "git")
            return std::unexpected(vtpty::ProcessStartError::ProgramNotFound);
        return _inner.start(std::move(spec), std::move(done));
    }

    void cancel(vtpty::ProcessToken token) override { _inner.cancel(token); }

    /// @return Every start() so far, in order.
    [[nodiscard]] std::vector<Recorded> recorded() const
    {
        auto const lock = std::scoped_lock { _mutex };
        return _recorded;
    }

  private:
    vtpty::IProcessRunner& _inner;
    mutable std::mutex _mutex;
    std::vector<Recorded> _recorded;
};

/// How a declared command ended, and what it printed.
struct CommandResult
{
    ProcCompletion completion = ProcCompletion::Exited;
    std::optional<int32_t> exitCode;
    std::string standardOutput;
    std::string standardError;
};

/// Norca's roots over a sandbox: `worktree_root` as @p worktreeRoot spells it, the repository.
[[nodiscard]] std::vector<ResolvedRoot> rootsOver(Manifest const& manifest,
                                                  GitSandbox const& sandbox,
                                                  std::filesystem::path const& worktreeRoot)
{
    auto const config = std::format(R"({{"worktree_root":"{}","repos":[{{"path":"{}"}}]}})",
                                    worktreeRoot.string(),
                                    sandbox.repository().string());
    auto roots = resolveRoots(manifest,
                              config,
                              (sandbox.root() / "home").string(),
                              core::platform::NativeFileSystem::instance(),
                              vtpty::NativePathStyle);
    REQUIRE(roots.has_value());
    return std::move(*roots);
}

/// Norca's declared processes over a sandbox, granted, on the native runner and opener.
class DeclaredCleanup
{
  public:
    /// @param sandbox What the commands run in; outlives this.
    /// @param worktreeRoot `worktree_root` as configured.
    DeclaredCleanup(GitSandbox const& sandbox, std::filesystem::path const& worktreeRoot):
        _recorder { sandbox.runner() },
        _roots { rootsOver(norcaManifest(), sandbox, worktreeRoot) },
        _processes { make(sandbox) }
    {
        _grants.record(HostId, GrantDigest, GrantState::Granted);
    }

    /// Like DeclaredCleanup(sandbox, sandbox.worktreeRoot()).
    explicit DeclaredCleanup(GitSandbox const& sandbox): DeclaredCleanup(sandbox, sandbox.worktreeRoot()) {}

    DeclaredCleanup(DeclaredCleanup const&) = delete;
    DeclaredCleanup(DeclaredCleanup&&) = delete;
    DeclaredCleanup& operator=(DeclaredCleanup const&) = delete;
    DeclaredCleanup& operator=(DeclaredCleanup&&) = delete;
    ~DeclaredCleanup() = default;

    /// Starts @p command in @p cwd.
    [[nodiscard]] std::expected<ProcessHandle, ProcessError> start(std::string_view command,
                                                                   std::filesystem::path const& cwd,
                                                                   ConfigMap const& arguments = {})
    {
        auto started = _processes->start(command, arguments, cwd.string(), "cleanup");
        if (started)
        {
            auto const lock = std::scoped_lock { _mutex };
            ++_started;
        }
        return started;
    }

    /// Waits for @p handle, the one process running, to end; takes what it printed and releases it.
    [[nodiscard]] CommandResult finish(ProcessHandle handle)
    {
        {
            auto lock = std::unique_lock { _mutex };
            _ended.wait(lock, [this] { return _finished >= _started; });
        }
        auto const infos = _processes->list();
        auto const info = std::ranges::find(infos, handle, &ProcessInfo::handle);
        REQUIRE(info != infos.end());
        REQUIRE(info->result.has_value());
        auto result = CommandResult { .completion = info->result->completion,
                                      .exitCode = info->result->exitCode,
                                      .standardOutput = take(handle, ProcStream::Stdout),
                                      .standardError = take(handle, ProcStream::Stderr) };
        REQUIRE(_processes->release(handle).has_value());
        return result;
    }

    [[nodiscard]] RecordingRunner const& recorder() const noexcept { return _recorder; }

  private:
    [[nodiscard]] std::unique_ptr<DeclaredProcesses> make(GitSandbox const& sandbox)
    {
        auto created = DeclaredProcesses::create(
            DeclaredProcessesConfig { .manifest = norcaManifest(),
                                      .roots = _roots,
                                      .inheritedEnvironment = sandbox.environmentEntries(),
                                      .hostId = std::string(HostId),
                                      .grantDigest = std::string(GrantDigest),
                                      .timeouts = {},
                                      .limits = {} },
            DeclaredProcessesServices { .runner = _recorder,
                                        .directories = vtpty::nativeDirectoryOpener(),
                                        .grants = _grants,
                                        .onFinished = [this] {
                                            {
                                                auto const lock = std::scoped_lock { _mutex };
                                                ++_finished;
                                            }
                                            _ended.notify_all();
                                        } });
        REQUIRE(created.has_value());
        return std::move(*created);
    }

    [[nodiscard]] std::string take(ProcessHandle handle, ProcStream stream) const
    {
        auto bytes = std::string {};
        while (true)
        {
            auto page = _processes->take(handle, stream, bytes.size());
            REQUIRE(page.has_value());
            bytes.append(page->bytes.begin(), page->bytes.end());
            if (page->remaining == 0)
                return bytes;
        }
    }

    RecordingRunner _recorder;
    FakeGrantStore _grants;
    std::mutex _mutex;
    std::condition_variable _ended;
    std::size_t _started = 0;
    std::size_t _finished = 0;
    std::vector<ResolvedRoot> _roots;
    std::unique_ptr<DeclaredProcesses> _processes; ///< Last: destroyed first, while what it calls lives.
};

} // namespace

TEST_CASE("GIT_ATTR_SOURCE and core.attributesFile reach exactly the cleanup commands",
          "[vtextension][git][cleanup]")
{
    auto const sandbox = sandboxOrSkip();
    // Shown on a passing run too, for whoever reads a CI log: which git ran, over which system configuration.
    WARN(std::format("{}; system configuration: {}", sandbox->gitVersion(), sandbox->systemConfiguration()));
    CHECK(sandbox->gitVersion().starts_with("git version "));

    auto const remote = sandbox->runGit(sandbox->repository(),
                                        { "git", "remote", "add", "origin", sandbox->repository().string() });
    REQUIRE(remote.exitCode == 0);
    using Value = std::pair<std::string_view, std::string>;
    auto const values = std::array {
        std::pair { "number"sv, std::string("1") },
        std::pair { "session"sv, std::string("01234567-89ab-4cde-8f01-23456789abcd") },
        std::pair { "remote"sv, std::string("origin") },
        std::pair { "model"sv, std::string("model") },
        std::pair { "branch"sv, std::string("agent/environment") },
        std::pair { "base"sv, std::string("main") },
        std::pair { "path"sv, (sandbox->worktreeRoot() / "environment").string() },
        std::pair { "query"sv, std::string("query") },
        std::pair { "jql"sv, std::string("assignee = currentUser()") },
        std::pair { "page"sv, std::string("1") },
        std::pair { "format"sv, std::string("1") },
        std::pair { "record"sv, std::string(R"({"format":1})") },
        std::pair { "plugin"sv, std::string("contour-workflows@contour-terminal") },
        std::pair { "source"sv, std::string("contour-terminal/claude-marketplace") },
    };

    auto const manifest = norcaManifest();
    for (auto const& table: { std::span<std::string_view const>(CleanupCommands),
                              std::span<std::string_view const>(SetupCommands) })
        for (auto const name: table)
            CHECK(std::ranges::contains(manifest.commands, name, &DeclaredCommand::name));

    auto cleanup = DeclaredCleanup(*sandbox);
    for (auto const& command: manifest.commands)
    {
        INFO(command.name);
        auto arguments = ConfigMap {};
        for (std::string_view const word: command.argvTemplate)
        {
            if (!word.starts_with('{') || !word.ends_with('}'))
                continue;
            auto const name = word.substr(1, word.size() - 2);
            auto const value = std::ranges::find(values, name, &Value::first);
            REQUIRE(value != values.end());
            arguments.emplace_back(std::string(name), value->second);
        }
        auto const cwd = command.root == "repos" ? sandbox->repository() : sandbox->worktree();
        auto const before = cleanup.recorder().recorded().size();
        auto const started = cleanup.start(command.name, cwd, arguments);
        auto const recorded = cleanup.recorder().recorded();
        REQUIRE(recorded.size() == before + 1);
        if (started)
        {
            [[maybe_unused]] auto const ended = cleanup.finish(*started);
        }

        auto const& environment = recorded.back().environment;
        auto const pairs = configPairsOf(environment);
        auto const attributesFile = std::ranges::find(
            pairs, "core.attributesFile"sv, &std::pair<std::string_view, std::string_view>::first);
        if (std::ranges::contains(CleanupCommands, std::string_view(command.name)))
        {
            CHECK(valueOf(environment, "GIT_ATTR_SOURCE") == EmptyTree);
            REQUIRE(attributesFile != pairs.end());
            CHECK(attributesFile->second == "/dev/null");
            CHECK(valueOf(environment, "GIT_OPTIONAL_LOCKS") == "0");
        }
        else
        {
            CHECK_FALSE(valueOf(environment, "GIT_ATTR_SOURCE").has_value());
            CHECK(attributesFile == pairs.end());
            CHECK_FALSE(valueOf(environment, "GIT_OPTIONAL_LOCKS").has_value());
        }
    }
}
