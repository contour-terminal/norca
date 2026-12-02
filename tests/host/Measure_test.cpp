// SPDX-License-Identifier: Apache-2.0
//
// The module norca built, timed in its largest callback and its dashboard's repaint. Hidden cases of their
// own tag, which `[guest]` (what CI runs) never selects; run them in a release tree with `norca_host_test
// "[guest-measure]"`.

#include <host/GuestFixtures.hpp>

using namespace norca::hosttest;
using namespace vtextension;
using namespace std::string_view_literals;

TEST_CASE("DaemonGuest: [.measure] the callback that receives the largest reply", "[.measure][guest-measure]")
{
    auto const seed = measuredSeed();
    auto memory = MemoryStore {};
    auto const withoutDisk = measureLargestCallback(memory, seed, nullptr);

    auto const directory = std::filesystem::path(NORCA_TEST_MEASURE_STORE_DIR);
    std::filesystem::remove_all(directory);
    auto const fileSystem = core::platform::NativeFileSystem {};
    auto const locker = vtpty::NativeFileLocker {};
    auto disk = FileExtensionStore::open(fileSystem, locker, directory, StoreLimits {});
    REQUIRE(disk.has_value());
    auto const withDisk = measureLargestCallback(*disk, seed, nullptr);

    auto const deadline = measuredLimits().callDeadline;
    std::println("update(procs) delivering prs-100.json and {} runs' calls, {} calls each:",
                 seed.runs.size(),
                 MeasuredRounds);
    std::println("  (a) store in memory:   min {} median {} max {} ({} store writes); headroom {} of {}",
                 withoutDisk.spread.min,
                 withoutDisk.spread.median,
                 withoutDisk.spread.max,
                 withoutDisk.storeWrites,
                 std::chrono::duration_cast<std::chrono::microseconds>(deadline) - withoutDisk.spread.max,
                 deadline);
    std::println("  (b) FileExtensionStore on {} ({}): min {} median {} max {} ({} store writes)",
                 directory.string(),
                 fileSystemTypeOf(directory),
                 withDisk.spread.min,
                 withDisk.spread.median,
                 withDisk.spread.max,
                 withDisk.storeWrites);
    // Every seeded run's call is taken in and its run stored, on disk too.
    REQUIRE(withDisk.storeWrites >= seed.runs.size() * MeasuredRounds);
    // (a) runs under the deadline; (b), whose durable writes the deadline pauses across, is recorded only.
    REQUIRE(withoutDisk.spread.max < deadline);
}

TEST_CASE("DaemonGuest: [.measure] the largest callback with two dashboards open",
          "[.measure][guest-measure]")
{
    // Two workspaces, each with its own dashboard (D12), both at the largest size measured.
    auto const seed = measuredSeed();
    auto memory = MemoryStore {};
    auto tabs = MeasuredTab {};
    tabs.alsoServed.push_back(TabInfo { .tab = "tab-2", .scheme = "norca", .cols = 120, .rows = 40 });
    auto const callback = measureLargestCallback(memory, seed, &tabs);

    auto const deadline = measuredLimits().callDeadline;
    std::println(
        "update(procs) delivering prs-100.json and {} runs' calls, two 120x40 dashboards open, {} calls:",
        seed.runs.size(),
        MeasuredRounds);
    std::println("  min {} median {} max {}; headroom {} of {}",
                 callback.spread.min,
                 callback.spread.median,
                 callback.spread.max,
                 std::chrono::duration_cast<std::chrono::microseconds>(deadline) - callback.spread.max,
                 deadline);
    REQUIRE(callback.spread.max < deadline);
}

TEST_CASE("DaemonGuest: [.measure] the dashboard's repaint", "[.measure][guest-measure]")
{
    auto const seed = measuredSeed();
    auto rig = RepaintRig { seed };
    auto const deadline =
        std::chrono::duration_cast<std::chrono::microseconds>(measuredLimits().callDeadline);

    // (a) A full repaint: the tab grows from 80x24 (Medium) to 120x40 (Wide).
    auto resized = std::vector<std::chrono::microseconds> {};
    for ([[maybe_unused]] auto const _: std::views::iota(0, MeasuredRounds))
    {
        rig.tab.info.cols = 80;
        rig.tab.info.rows = 24;
        rig.update(DaemonHint::Tabs);
        rig.tab.info.cols = 120;
        rig.tab.info.rows = 40;
        resized.push_back(rig.timed(DaemonHint::Tabs));
    }

    // (b) An incremental one: one arrow, down and back up in turn (the Fleet has fewer rows than there are
    // rounds, and a selection at its end moves no further, which repaints nothing); then a chunk of
    // KeysPerChunk, down and back up in turn.
    auto oneKey = std::vector<std::chrono::microseconds> {};
    for (auto const round: std::views::iota(0, MeasuredRounds))
    {
        rig.tab.type(round % 2 == 0 ? DownKey : UpKey);
        oneKey.push_back(rig.timed(DaemonHint::Tabs));
    }
    rig.tab.type("\x1b[H"sv);
    rig.update(DaemonHint::Tabs);
    auto manyKeys = std::vector<std::chrono::microseconds> {};
    for (auto const round: std::views::iota(0, MeasuredRounds))
    {
        rig.tab.type(repeated(round % 2 == 0 ? DownKey : UpKey, KeysPerChunk));
        manyKeys.push_back(rig.timed(DaemonHint::Tabs));
    }

    // (c) The largest callback with the tab open: the reply taken in, the store in memory, and the repaint.
    auto memory = MemoryStore {};
    auto tab = MeasuredTab {};
    auto const callback = measureLargestCallback(memory, seed, &tab);

    auto const rows = std::array {
        std::pair { "(a) update(tabs) after a resize 80x24 -> 120x40", spreadOf(std::move(resized)) },
        std::pair { "(b) update(tabs) after one arrow", spreadOf(std::move(oneKey)) },
        std::pair { "(b) update(tabs) after a chunk of 50 arrows", spreadOf(std::move(manyKeys)) },
        std::pair { "(c) update(procs) delivering prs-100.json, tab open", callback.spread },
    };
    std::println("the dashboard's repaint, 120x40, prs-100.json and {} runs, {} calls each:",
                 seed.runs.size(),
                 MeasuredRounds);
    for (auto const& [name, spread]: rows)
        std::println("  {}: min {} median {} max {}; headroom {} of {}",
                     name,
                     spread.min,
                     spread.median,
                     spread.max,
                     deadline - spread.max,
                     deadline);
    for (auto const& [name, spread]: rows)
    {
        CAPTURE(name);
        REQUIRE(spread.max < deadline);
    }
}

namespace
{

/// @return @p seed, its configuration given a task for pull requests: the measured runs' has one for issues
///         only, and the start dialog is measured on the first row, a pull request.
[[nodiscard]] MeasuredSeed withPullRequestTask(MeasuredSeed seed)
{
    constexpr auto Tasks = R"("tasks":[)"sv;
    auto const at = seed.configJson.find(Tasks);
    REQUIRE(at != std::string::npos);
    seed.configJson.insert(at + Tasks.size(),
                           R"({"id":"fix_ci","key":"f","label":"fix CI","applies_to":"pr","model":"sonnet",)"
                           R"("prompt":"/contour-workflows:fix-ci {url}"},)");
    return seed;
}

} // namespace

TEST_CASE("DaemonGuest: [.measure] the start dialog's repaint", "[.measure][guest-measure]")
{
    auto const deadline =
        std::chrono::duration_cast<std::chrono::microseconds>(measuredLimits().callDeadline);
    // The measured runs fill every agent slot, so the dialog draws the refusal; with no run it draws what the
    // dispatch would start, command line included.
    auto const seeds = std::array {
        std::pair { "the four measured runs (the dialog refuses: max_agents)",
                    withPullRequestTask(measuredSeed()) },
        std::pair { "no run (the dialog shows the whole dispatch)",
                    MeasuredSeed { .configJson = std::string(NorcaConfig), .runs = {} } },
    };
    constexpr auto Title = "Start agent"sv;
    // The dialog opens from the Work view (`w`) on the row below the first group's header (⏎ on the header
    // folds it); the opening ⏎ is what is timed.
    auto const prepare = [](RepaintRig& rig) {
        rig.tab.type("w"sv);
        rig.update(DaemonHint::Tabs);
        rig.tab.type("\x1b[B"sv);
        rig.update(DaemonHint::Tabs);
    };
    for (auto const& [label, seed]: seeds)
    {
        CAPTURE(label);
        // (a) The dialog opened over the 120x40 Work view with ⏎. The rig's clock stands still, so each round
        // opens it in a rig of its own, the lists already taken in.
        auto opened = std::vector<std::chrono::microseconds> {};
        for ([[maybe_unused]] auto const _: std::views::iota(0, MeasuredRounds))
        {
            auto fresh = RepaintRig { seed };
            prepare(fresh);
            fresh.tab.type("\r"sv);
            opened.push_back(fresh.timed(DaemonHint::Tabs));
            REQUIRE(textOf(fresh.tab.taken).contains(Title));
        }

        auto rig = RepaintRig { seed };
        // (b) A full repaint with the dialog open: the tab grows from 80x24 to 120x40.
        prepare(rig);
        rig.tab.type("\r"sv);
        rig.update(DaemonHint::Tabs);
        auto resized = std::vector<std::chrono::microseconds> {};
        for ([[maybe_unused]] auto const _: std::views::iota(0, MeasuredRounds))
        {
            rig.tab.info.cols = 80;
            rig.tab.info.rows = 24;
            rig.update(DaemonHint::Tabs);
            rig.tab.info.cols = 120;
            rig.tab.info.rows = 40;
            resized.push_back(rig.timed(DaemonHint::Tabs));
            REQUIRE(textOf(rig.tab.taken).contains(Title));
        }

        // (c) Incremental: one key in the dialog (Tab to the model, then →: the model cycled); 50 characters
        // typed into the note at once (Tab on to the permissions and the note, which has the keys).
        rig.tab.type("\t\t"sv);
        rig.update(DaemonHint::Tabs);
        auto oneKey = std::vector<std::chrono::microseconds> {};
        for ([[maybe_unused]] auto const _: std::views::iota(0, MeasuredRounds))
        {
            rig.tab.type("\x1b[C"sv);
            oneKey.push_back(rig.timed(DaemonHint::Tabs));
            // The model's name is what the key repaints.
            REQUIRE((textOf(rig.tab.taken).contains("opus") || textOf(rig.tab.taken).contains("sonnet")));
        }
        rig.tab.type("\t\t"sv);
        rig.update(DaemonHint::Tabs);
        auto note = std::vector<std::chrono::microseconds> {};
        for (auto const round: std::views::iota(0, MeasuredRounds))
        {
            rig.tab.type(repeated("x"sv, KeysPerChunk));
            note.push_back(rig.timed(DaemonHint::Tabs));
            // The note has the keys: what was typed is drawn (the first time; the field is full after it).
            if (round == 0)
                REQUIRE(textOf(rig.tab.taken).contains("xxxxxxxxxx"));
        }

        auto const rows = std::array {
            std::pair { "(a) update(tabs) opening the dialog with enter", spreadOf(std::move(opened)) },
            std::pair { "(b) update(tabs) after a resize 80x24 -> 120x40, dialog open",
                        spreadOf(std::move(resized)) },
            std::pair { "(c) update(tabs) after one key in the dialog", spreadOf(std::move(oneKey)) },
            std::pair { "(c) update(tabs) after 50 characters of note", spreadOf(std::move(note)) },
        };
        std::println(
            "the start dialog's repaint, 120x40, prs-100.json, {}, {} calls each:", label, MeasuredRounds);
        for (auto const& [name, spread]: rows)
            std::println("  {}: min {} median {} max {}; headroom {} of {}",
                         name,
                         spread.min,
                         spread.median,
                         spread.max,
                         deadline - spread.max,
                         deadline);
        for (auto const& [name, spread]: rows)
        {
            CAPTURE(name);
            REQUIRE(spread.max < deadline);
        }
    }
}

namespace
{

/// The worst-case transcript page: 30 entries of 2 KiB of text, every byte a `"` or a `\` that JSON escapes,
/// so about 124 KiB as `contour agent transcript --json` prints it.
[[nodiscard]] std::string worstTranscriptPage()
{
    constexpr auto Entries = 30;
    constexpr auto TextBytes = std::size_t { 2048 };
    auto escaped = std::string {};
    while (escaped.size() < 2 * TextBytes)
        escaped += R"(\"\\)";
    escaped.resize(2 * TextBytes);
    auto page = std::string { R"({"format":1,"session":"00000000-0000-4000-8000-000000000001",)"
                              R"("writtenBy":"2.1.328","page":1,"pages":3,"notUnderstood":0,"entries":[)" };
    for (auto const index: std::views::iota(0, Entries))
        page += std::format(R"({}{{"kind":"{}","time":"2026-11-19T18:36:55.086Z","text":"{}"}})",
                            index == 0 ? "" : ",",
                            index % 2 == 0 ? "tool-result" : "assistant",
                            escaped);
    return page + "]}";
}

/// @return A status board of 64 KiB, the most a file read returns: a markdown list of short lines.
[[nodiscard]] std::string largestBoard()
{
    constexpr auto Bytes = std::size_t { 64 } * 1024;
    auto board = std::string { "# Status\n\n" };
    for (auto index = 0; board.size() < Bytes; ++index)
        board += std::format(
            "- step {}: reproduced, fixed and tested the reflow of a wrapped line's last cell\n", index);
    board.resize(Bytes);
    return board;
}

} // namespace

namespace
{

/// How many `update(procs)` calls the worst page may take to be taken in.
constexpr auto MaxChunkUpdates = 40;

/// What the worst page draws: its text is nothing but quotes, escaped by the JSON the page is printed as.
constexpr auto EscapedQuotes = std::string_view { "\\\"\\\"\\\"\\\"" };

} // namespace

TEST_CASE("DaemonGuest: [.measure] the transcript's and the board's repaint", "[.measure][guest-measure]")
{
    auto const deadline =
        std::chrono::duration_cast<std::chrono::microseconds>(measuredLimits().callDeadline);
    auto const seed = measuredSeed();
    auto const page = worstTranscriptPage();
    auto const board = largestBoard();
    std::println("the worst transcript page is {} bytes; the board {} bytes", page.size(), board.size());

    // (a) The worst page asked for with `t` on the last run's row, and taken in: the guest reads it in
    // chunks, one `update(procs)` each, and draws it once it has it all. Each round asks in a rig of its own,
    // with nothing of the page held.
    auto const settle = [](RepaintRig& rig) {
        // Finished runs are what offer a transcript: the runs end by the first calls, and are done after a
        // few.
        for ([[maybe_unused]] auto const _: std::views::iota(0, 3))
        {
            rig.update(DaemonHint::Procs);
            rig.update(DaemonHint::Wake);
        }
    };
    // End is the Fleet's `+ new task`; the row above it is the last run.
    auto constexpr LastRun = "\x1b[F\x1b[A"sv;
    auto const lastRun = [&](RepaintRig& rig) {
        settle(rig);
        rig.tab.type(LastRun);
        rig.update(DaemonHint::Tabs);
    };
    auto asked = std::vector<std::chrono::microseconds> {};
    auto delivered = std::vector<std::chrono::microseconds> {};
    auto transcriptRig = std::unique_ptr<RepaintRig> {};
    for ([[maybe_unused]] auto const _: std::views::iota(0, MeasuredRounds))
    {
        transcriptRig = std::make_unique<RepaintRig>(
            seed, "github/prs-100.json", measuredLimits(), MeasuredReads { .transcriptPage = page });
        lastRun(*transcriptRig);
        transcriptRig->tab.type("t"sv);
        asked.push_back(transcriptRig->timedAny(DaemonHint::Tabs));
        REQUIRE(transcriptRig->transcriptReads() > 0);
        auto drawn = false;
        for (auto update = 0; !drawn && update < MaxChunkUpdates; ++update)
        {
            delivered.push_back(transcriptRig->timedAny(DaemonHint::Procs));
            drawn = textOf(transcriptRig->tab.taken).contains(EscapedQuotes);
        }
        REQUIRE(drawn);
    }
    auto& transcript = *transcriptRig;

    // (b) A full repaint of the page: the tab grows from 80x24 to 120x40, the page wrapped anew.
    auto resized = std::vector<std::chrono::microseconds> {};
    for ([[maybe_unused]] auto const _: std::views::iota(0, MeasuredRounds))
    {
        transcript.tab.info.cols = 80;
        transcript.tab.info.rows = 24;
        transcript.update(DaemonHint::Tabs);
        transcript.tab.info.cols = 120;
        transcript.tab.info.rows = 40;
        resized.push_back(transcript.timed(DaemonHint::Tabs));
    }

    // (c) Scrolling the page by a screen, up and back down (a followed page rests at its end, which a page
    // down leaves where it is).
    auto scrolled = std::vector<std::chrono::microseconds> {};
    for (auto const round: std::views::iota(0, MeasuredRounds))
    {
        transcript.tab.type(round % 2 == 0 ? "\x1b[5~"sv : "\x1b[6~"sv);
        scrolled.push_back(transcript.timed(DaemonHint::Tabs));
    }

    // (d) The 64 KiB board read and drawn: the Fleet's Board tab reads the selected run's board on its own,
    // so the rig settles with no board to read, which is then served, and the last run is selected: the
    // call that reads and draws its board is the one timed. Each round has a rig of its own.
    auto shown = std::vector<std::chrono::microseconds> {};
    auto boardRig = std::unique_ptr<RepaintRig> {};
    for ([[maybe_unused]] auto const _: std::views::iota(0, MeasuredRounds))
    {
        boardRig = std::make_unique<RepaintRig>(seed);
        settle(*boardRig);
        boardRig->serve(MeasuredReads { .board = board });
        boardRig->tab.type(LastRun);
        shown.push_back(boardRig->timedAny(DaemonHint::Tabs));
        // Drawn by the call that asks, or by the calls that take the board in.
        auto drawn = textOf(boardRig->tab.taken).contains("reflow");
        for (auto update = 0; !drawn && update < MaxChunkUpdates; ++update)
        {
            shown.push_back(boardRig->timedAny(DaemonHint::Tabs));
            drawn = textOf(boardRig->tab.taken).contains("reflow");
        }
        REQUIRE(drawn);
    }
    auto& boards = *boardRig;
    // (e) A full repaint of the board: the tab grows from 80x24 to 120x40, the board wrapped anew.
    auto boardResized = std::vector<std::chrono::microseconds> {};
    for ([[maybe_unused]] auto const _: std::views::iota(0, MeasuredRounds))
    {
        boards.tab.info.cols = 80;
        boards.tab.info.rows = 24;
        boards.update(DaemonHint::Tabs);
        boards.tab.info.cols = 120;
        boards.tab.info.rows = 40;
        boardResized.push_back(boards.timed(DaemonHint::Tabs));
    }

    auto const rows = std::array {
        std::pair { "(a) update(tabs) asking for the page with t", spreadOf(std::move(asked)) },
        std::pair { "(a) update(procs) delivering the worst page, drawn", spreadOf(std::move(delivered)) },
        std::pair { "(b) update(tabs) after a resize 80x24 -> 120x40, page shown",
                    spreadOf(std::move(resized)) },
        std::pair { "(c) update(tabs) after a page key", spreadOf(std::move(scrolled)) },
        std::pair { "(d) update(tabs) reading and drawing the 64 KiB board", spreadOf(std::move(shown)) },
        std::pair { "(e) update(tabs) after a resize 80x24 -> 120x40, board shown",
                    spreadOf(std::move(boardResized)) },
    };
    std::println("the transcript's and the board's repaint, 120x40, prs-100.json, {} calls each:",
                 MeasuredRounds);
    for (auto const& [name, spread]: rows)
        std::println("  {}: min {} median {} max {}; headroom {} of {}",
                     name,
                     spread.min,
                     spread.median,
                     spread.max,
                     deadline - spread.max,
                     deadline);
    for (auto const& [name, spread]: rows)
    {
        CAPTURE(name);
        REQUIRE(spread.max < deadline);
    }
}
