// SPDX-License-Identifier: Apache-2.0
//
// What norca's declared commands answer in the host tests: the recorded output of the tools it runs
// (src/norca/core/testdata), through Contour's FixtureProcessRunner.
#pragma once

#include <array>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <vtextension/testing/FixtureProcessRunner.hpp>

namespace norca::hosttest
{

/// norca's answers: `gh` logged in, the agents' hooks installed, the default branch, five pull requests, the
/// issues, and the worktree list.
inline constexpr auto NorcaFixtureAnswers = std::array {
    vtextension::testing::FixtureAnswer { .program = "gh", .verb = "auth", .fixture = {} },
    vtextension::testing::FixtureAnswer {
        .program = "contour", .verb = "agent", .fixture = "contour/setup-hooks-present.json" },
    vtextension::testing::FixtureAnswer {
        .program = "gh", .verb = "repo", .fixture = "github/default-branch.json" },
    vtextension::testing::FixtureAnswer { .program = "gh", .verb = "pr", .fixture = "github/prs-open.json" },
    vtextension::testing::FixtureAnswer {
        .program = "gh", .verb = "issue", .fixture = "github/issues-open.json" },
    vtextension::testing::FixtureAnswer {
        .program = "git", .verb = "worktree", .fixture = "git/worktree-list.porcelain-z" },
};

/// @param mainCheckout The repository's main checkout, whose `.git` a linked worktree's git names.
/// @return What the removal checks' commands answer in a clean worktree of @p mainCheckout that nothing
///         filters, whose HEAD one ref holds, with no operation in progress and nothing changed: what lets
///         an ending run's worktree be removed. `git-clean` and `git-worktree-remove` print nothing.
[[nodiscard]] inline std::vector<vtextension::testing::ScriptedAnswer> cleanWorktreeAnswers(
    std::string_view mainCheckout)
{
    auto const printing = [](std::vector<std::string> prefix, std::string output) {
        return vtextension::testing::ScriptedAnswer { .prefix = std::move(prefix),
                                                      .standardOutput = std::move(output),
                                                      .exitCode = 0,
                                                      .effect = {},
                                                      .times = std::nullopt };
    };
    return {
        printing({ "git", "rev-parse", "--path-format=absolute", "--git-common-dir" },
                 std::format("{}/.git\n", mainCheckout)),
        printing({ "git", "ls-files", "-v", "--stage" },
                 "H 100644 e69de29bb2d1d6434b8b29ae775ad8c2e48c5391 0\ta.txt\n"),
        printing({ "git", "for-each-ref", "--count=1", "--contains", "HEAD" },
                 "e6e8346832d4ba7a25fbaa38301c781b5cbb5ebe commit\trefs/remotes/origin/master\n"),
        printing({ "git", "-c", "status.displayCommentPrefix=false" },
                 "HEAD detached at origin/master\nnothing to commit, working tree clean\n"),
        printing({ "git", "status", "--porcelain" }, {}),
    };
}

} // namespace norca::hosttest
