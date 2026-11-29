// SPDX-License-Identifier: Apache-2.0
#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>
#include <string>
#include <string_view>

#include <norca/core/ArgumentKinds.hpp>
#include <norca/core/HostPaths.hpp>
#include <norca/core/Model.hpp>
#include <norca/core/Naming.hpp>

namespace
{

using norca::Stamp;

struct StampRow
{
    uint64_t unixMs = 0;
    int32_t utcOffsetMinutes = 0;
    Stamp expected;
};

// `date -u -d @1794578927` prints Fri Nov 13 14:08:47 UTC 2026; `date -u -d @1835438400` prints
// Tue Feb 29 12:00:00 UTC 2028.
constexpr auto StampRows = std::array {
    StampRow { .unixMs = 1794578927000,
               .utcOffsetMinutes = 60,
               .expected = { .year = 2026, .month = 11, .day = 13, .hour = 15, .minute = 8, .second = 47 } },
    StampRow { .unixMs = 1794578927000,
               .utcOffsetMinutes = -480,
               .expected = { .year = 2026, .month = 11, .day = 13, .hour = 6, .minute = 8, .second = 47 } },
    StampRow { .unixMs = 1835438400000,
               .utcOffsetMinutes = 0,
               .expected = { .year = 2028, .month = 2, .day = 29, .hour = 12, .minute = 0, .second = 0 } },
    // Beyond the brief: the milliseconds are dropped, an offset moves the date, the epoch's edges.
    StampRow { .unixMs = 1794578927999,
               .utcOffsetMinutes = 0,
               .expected = { .year = 2026, .month = 11, .day = 13, .hour = 14, .minute = 8, .second = 47 } },
    StampRow { .unixMs = 1794578927000,
               .utcOffsetMinutes = 600,
               .expected = { .year = 2026, .month = 11, .day = 14, .hour = 0, .minute = 8, .second = 47 } },
    StampRow { .unixMs = 0,
               .utcOffsetMinutes = 0,
               .expected = { .year = 1970, .month = 1, .day = 1, .hour = 0, .minute = 0, .second = 0 } },
    StampRow { .unixMs = 0,
               .utcOffsetMinutes = -330,
               .expected = { .year = 1969, .month = 12, .day = 31, .hour = 18, .minute = 30, .second = 0 } },
    StampRow { .unixMs = UINT64_MAX,
               .utcOffsetMinutes = 0,
               .expected = { .year = 9999, .month = 12, .day = 31, .hour = 23, .minute = 59, .second = 59 } },
    // An offset that lands on a leap day, from either side (`date -u -d @1835393400`: 2028-02-28 23:30:00,
    // `date -u -d @1835483400`: 2028-03-01 00:30:00), and one across a month's end (`date -u -d
    // @1796081400`: 2026-11-30 23:30:00).
    StampRow { .unixMs = 1835393400000,
               .utcOffsetMinutes = 60,
               .expected = { .year = 2028, .month = 2, .day = 29, .hour = 0, .minute = 30, .second = 0 } },
    StampRow { .unixMs = 1835483400000,
               .utcOffsetMinutes = -60,
               .expected = { .year = 2028, .month = 2, .day = 29, .hour = 23, .minute = 30, .second = 0 } },
    StampRow { .unixMs = 1796081400000,
               .utcOffsetMinutes = 60,
               .expected = { .year = 2026, .month = 12, .day = 1, .hour = 0, .minute = 30, .second = 0 } },
    // The extreme real offsets, +14 h and -12 h.
    StampRow { .unixMs = 1794578927000,
               .utcOffsetMinutes = 840,
               .expected = { .year = 2026, .month = 11, .day = 14, .hour = 4, .minute = 8, .second = 47 } },
    StampRow { .unixMs = 1794578927000,
               .utcOffsetMinutes = -720,
               .expected = { .year = 2026, .month = 11, .day = 13, .hour = 2, .minute = 8, .second = 47 } },
    // Offsets beyond a day are clamped to one.
    StampRow { .unixMs = 1794578927000,
               .utcOffsetMinutes = INT32_MAX,
               .expected = { .year = 2026, .month = 11, .day = 14, .hour = 14, .minute = 8, .second = 47 } },
    StampRow { .unixMs = 1794578927000,
               .utcOffsetMinutes = INT32_MIN,
               .expected = { .year = 2026, .month = 11, .day = 12, .hour = 14, .minute = 8, .second = 47 } },
    // The year keeps four digits: a local time past 9999 counts as its last second.
    StampRow { .unixMs = norca::MaxStampUnixMs,
               .utcOffsetMinutes = 60,
               .expected = { .year = 9999, .month = 12, .day = 31, .hour = 23, .minute = 59, .second = 59 } },
    StampRow { .unixMs = UINT64_MAX,
               .utcOffsetMinutes = norca::MaxUtcOffsetMinutes,
               .expected = { .year = 9999, .month = 12, .day = 31, .hour = 23, .minute = 59, .second = 59 } },
    StampRow { .unixMs = norca::MaxStampUnixMs,
               .utcOffsetMinutes = -60,
               .expected = { .year = 9999, .month = 12, .day = 31, .hour = 22, .minute = 59, .second = 59 } },
};

static_assert(norca::stampFromUnixMs(StampRows[0].unixMs, StampRows[0].utcOffsetMinutes)
              == StampRows[0].expected);
static_assert(norca::stampFromUnixMs(StampRows[1].unixMs, StampRows[1].utcOffsetMinutes)
              == StampRows[1].expected);
static_assert(norca::stampFromUnixMs(StampRows[2].unixMs, StampRows[2].utcOffsetMinutes)
              == StampRows[2].expected);

/// What a row expects of isJiraKey.
enum class KeyExpectation : uint8_t
{
    Rejected,
    Accepted,
};

struct JiraKeyRow
{
    std::string_view text;
    KeyExpectation expectation;
};

constexpr auto JiraKeyRows = std::array {
    JiraKeyRow { .text = "CT-418", .expectation = KeyExpectation::Accepted },
    JiraKeyRow { .text = "AB2-1", .expectation = KeyExpectation::Accepted },
    JiraKeyRow { .text = "ct-418", .expectation = KeyExpectation::Rejected },
    JiraKeyRow { .text = "C-1", .expectation = KeyExpectation::Rejected },
    JiraKeyRow { .text = "CT-", .expectation = KeyExpectation::Rejected },
    JiraKeyRow { .text = "CT-1a", .expectation = KeyExpectation::Rejected },
    JiraKeyRow { .text = "CT-1 ", .expectation = KeyExpectation::Rejected },
    JiraKeyRow { .text = "-CT-1", .expectation = KeyExpectation::Rejected },
    // Beyond the brief: the empty key, a digit first, two dashes, and the length bound.
    JiraKeyRow { .text = "", .expectation = KeyExpectation::Rejected },
    JiraKeyRow { .text = "2C-1", .expectation = KeyExpectation::Rejected },
    JiraKeyRow { .text = "CT-1-2", .expectation = KeyExpectation::Rejected },
    JiraKeyRow { .text = "ABCDEFGHIJKLMNOPQRSTUVWXYZ-12345", .expectation = KeyExpectation::Accepted },
    JiraKeyRow { .text = "ABCDEFGHIJKLMNOPQRSTUVWXYZ-123456", .expectation = KeyExpectation::Rejected },
};

static_assert(norca::isJiraKey("CT-418"));
static_assert(!norca::isJiraKey("ct-418"));

struct NameRow
{
    norca::ItemRef item;
    std::string_view slug;
    std::string_view runId;
    std::string_view branch;
    std::string_view worktree;
};

/// 2026-11-13 15:08:47, the first stamp above.
constexpr auto Afternoon =
    Stamp { .year = 2026, .month = 11, .day = 13, .hour = 15, .minute = 8, .second = 47 };

} // namespace

TEST_CASE("Naming", "[norca][naming]")
{
    SECTION("stampFromUnixMs")
    {
        for (auto const& row: StampRows)
        {
            CAPTURE(row.unixMs, row.utcOffsetMinutes);
            auto const stamp = norca::stampFromUnixMs(row.unixMs, row.utcOffsetMinutes);
            CAPTURE(stamp.year, stamp.month, stamp.day, stamp.hour, stamp.minute, stamp.second);
            CHECK(stamp == row.expected);
        }
    }

    SECTION("isJiraKey")
    {
        for (auto const& row: JiraKeyRows)
        {
            CAPTURE(row.text, row.expectation);
            CHECK(norca::isJiraKey(row.text) == (row.expectation == KeyExpectation::Accepted));
        }
    }

    SECTION("names")
    {
        auto const rows = std::array {
            NameRow { .item = norca::ChangeRequestRef { .number = 2334 },
                      .slug = "pr-2334",
                      .runId = "pr-2334-20261113-150847",
                      .branch = "agent/pr-2334-20261113-150847",
                      .worktree = "/home/u/wt/contour/pr-2334-20261113-150847" },
            NameRow { .item = norca::IssueRef { .number = 2301 },
                      .slug = "issue-2301",
                      .runId = "issue-2301-20261113-150847",
                      .branch = "agent/issue-2301-20261113-150847",
                      .worktree = "/home/u/wt/contour/issue-2301-20261113-150847" },
            NameRow { .item = norca::TopicRef { .slug = "fix-the-ci-flake" },
                      .slug = "topic-fix-the-ci-flake",
                      .runId = "topic-fix-the-ci-flake-20261113-150847",
                      .branch = "agent/topic-fix-the-ci-flake-20261113-150847",
                      .worktree = "/home/u/wt/contour/topic-fix-the-ci-flake-20261113-150847" },
            NameRow { .item = norca::JiraRef { .key = "CT-418" },
                      .slug = "ct-418",
                      .runId = "ct-418-20261113-150847",
                      .branch = "agent/ct-418-20261113-150847",
                      .worktree = "/home/u/wt/contour/ct-418-20261113-150847" },
            // The largest number and the longest key still make a Name.
            NameRow { .item = norca::IssueRef { .number = UINT64_MAX },
                      .slug = "issue-18446744073709551615",
                      .runId = "issue-18446744073709551615-20261113-150847",
                      .branch = "agent/issue-18446744073709551615-20261113-150847",
                      .worktree = "/home/u/wt/contour/issue-18446744073709551615-20261113-150847" },
            NameRow { .item = norca::JiraRef { .key = "ABCDEFGHIJKLMNOPQRSTUVWXYZ-12345" },
                      .slug = "abcdefghijklmnopqrstuvwxyz-12345",
                      .runId = "abcdefghijklmnopqrstuvwxyz-12345-20261113-150847",
                      .branch = "agent/abcdefghijklmnopqrstuvwxyz-12345-20261113-150847",
                      .worktree = "/home/u/wt/contour/abcdefghijklmnopqrstuvwxyz-12345-20261113-150847" },
        };
        for (auto const& row: rows)
        {
            CAPTURE(row.slug, row.runId, row.branch, row.worktree);
            auto const slug = norca::itemSlug(row.item);
            REQUIRE(slug.has_value());
            CHECK(*slug == row.slug);
            auto const runId = norca::runId(row.item, Afternoon);
            REQUIRE(runId.has_value());
            CHECK(runId->text() == row.runId);
            CHECK(norca::argumentAccepts(norca::ArgumentKind::Name, runId->text()));
            auto const branch = norca::branchName(*runId);
            CHECK(branch == row.branch);
            CHECK(norca::argumentAccepts(norca::ArgumentKind::Ref, branch));
            auto const worktree =
                norca::worktreePath("/home/u/wt", "contour", *runId, norca::PathStyle::Posix);
            CHECK(worktree == row.worktree);
            CHECK(norca::argumentAccepts(norca::ArgumentKind::Path, worktree));
            // A Windows host's worktree root is joined with its own separator.
            auto const windows =
                norca::worktreePath(R"(C:\wt)", "contour", *runId, norca::PathStyle::Windows);
            CHECK(windows == std::string(R"(C:\wt\contour\)") + std::string(runId->text()));
            CHECK(norca::argumentAccepts(norca::ArgumentKind::Path, windows));
        }
    }

    SECTION("a second run of an item in one second takes an ordinal")
    {
        auto const item = norca::ItemRef { norca::ChangeRequestRef { .number = 2334 } };
        CHECK(norca::runId(item, Afternoon, 1)->text() == "pr-2334-20261113-150847");
        CHECK(norca::runId(item, Afternoon, 2)->text() == "pr-2334-20261113-150847-2");
        auto const longest =
            norca::ItemRef { norca::JiraRef { .key = "ABCDEFGHIJKLMNOPQRSTUVWXYZ-12345" } };
        auto const id = norca::runId(longest, Afternoon, 99);
        REQUIRE(id.has_value());
        CHECK(norca::argumentAccepts(norca::ArgumentKind::Name, id->text()));
    }

    SECTION("a key that is not a Jira key makes no run id")
    {
        constexpr auto Keys = std::array<std::string_view, 7> {
            "../evil", "", "ct-418", "CT-", "CT-1 ", "-CT-1", "ABCDEFGHIJKLMNOPQRSTUVWXYZ-123456",
        };
        for (auto const key: Keys)
        {
            CAPTURE(key);
            auto const item = norca::ItemRef { norca::JiraRef { .key = std::string { key } } };
            auto const slug = norca::itemSlug(item);
            REQUIRE_FALSE(slug.has_value());
            CHECK(slug.error() == norca::NamingError::NotJiraKey);
            auto const runId = norca::runId(item, Afternoon);
            REQUIRE_FALSE(runId.has_value());
            CHECK(runId.error() == norca::NamingError::NotJiraKey);
        }
    }

    SECTION("every run id is a Name, whatever the stamp")
    {
        constexpr auto Stamps = std::array {
            norca::stampFromUnixMs(0, -norca::MaxUtcOffsetMinutes),
            norca::stampFromUnixMs(UINT64_MAX, norca::MaxUtcOffsetMinutes),
            Afternoon,
        };
        for (auto const& stamp: Stamps)
        {
            CAPTURE(stamp.year, stamp.month, stamp.day, stamp.hour, stamp.minute, stamp.second);
            auto const runId = norca::runId(norca::IssueRef { .number = UINT64_MAX }, stamp);
            REQUIRE(runId.has_value());
            CHECK(runId->text().size()
                  == std::string_view { "issue-18446744073709551615-20261113-150847" }.size());
            CHECK(norca::argumentAccepts(norca::ArgumentKind::Name, runId->text()));
            CHECK(norca::argumentAccepts(norca::ArgumentKind::Ref,
                                                norca::branchName(*runId)));
            CHECK(norca::argumentAccepts(
                norca::ArgumentKind::Path,
                norca::worktreePath("/w", "r", *runId, norca::PathStyle::Posix)));
        }
    }
}

TEST_CASE("Naming.topicSlug", "[norca][naming]")
{
    struct Row
    {
        std::string_view text;
        std::string_view slug;
    };
    auto const longest = std::string(norca::MaxTopicSlugChars, 'a');
    for (auto const& row: std::array {
             Row { .text = "Fix the CI flake!", .slug = "fix-the-ci-flake" },
             // Anything but ASCII letters and digits folds into one dash; none leads or trails.
             Row { .text = "  \xc3\x9c"
                           "BER  dash--es ",
                   .slug = "ber-dash-es" },
             Row { .text = "v2.1 release", .slug = "v2-1-release" },
             Row { .text = "!!!", .slug = "topic" },
             Row { .text = "", .slug = "topic" },
         })
    {
        CAPTURE(row.text);
        CHECK(norca::topicSlug(row.text) == row.slug);
    }
    // Cut at MaxTopicSlugChars, and a dash the cut leaves last goes too.
    CHECK(norca::topicSlug(std::string(60, 'a')) == longest);
    CHECK(norca::topicSlug(std::string(39, 'a') + " b") == std::string(39, 'a'));
}

TEST_CASE("Naming.itemKey", "[norca][naming]")
{
    // The key a task's prompt sees as {key}: a Jira key as it is, a forge number in decimal, and none for a
    // topic.
    CHECK(norca::itemKey(norca::JiraRef { .key = "DEV-1234" }) == "DEV-1234");
    CHECK(norca::itemKey(norca::ChangeRequestRef { .number = 42 }) == "42");
    CHECK(norca::itemKey(norca::IssueRef { .number = 7 }) == "7");
    CHECK(norca::itemKey(norca::TopicRef { .slug = "fix-ci" }).empty());
}
