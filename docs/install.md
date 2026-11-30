# Installing norca into Contour

norca is the agent orchestrator for Contour: a daemon extension for handing pull-request and issue work to Claude
Code agents. Its tab, `norca://`, lists your open merge requests and tickets in its Work view, grouped by what they
need from you, with their pipeline, review, conflicts and Jira status; and in its Agents view the agents you
started and the runs that finished. `n` starts a custom task. Starting an agent is a key and a
confirmation: norca makes a git worktree on a branch of its own, opens a tab running `claude` in
it, and removes the worktree when the run ends, unless it still holds work. From the same tab you read what an agent
reports on its board and page through its transcript, also after the run has finished.

Contour does not bundle norca: it is a module of its own, `norca.wasm`, released from
[contour-terminal/norca](https://github.com/contour-terminal/norca/releases). Being installed runs nothing: the
daemon loads it only for a `daemon.extensions.norca` entry, and runs it only once a window has
[granted it](https://github.com/contour-terminal/contour/blob/master/docs/extensions.md#daemon-extensions-granting).

## Installing

1. Take `norca.wasm` and `SHA256SUMS` from a [release](https://github.com/contour-terminal/norca/releases). Each
   release's notes name the Contour commit it needs: a Contour older than that refuses or misreads the module.
2. Check it, and put it where the configuration will name it:

   ```sh
   sha256sum --check --ignore-missing SHA256SUMS      # macOS: shasum -a 256 --check --ignore-missing SHA256SUMS
   install -D norca.wasm ~/.local/share/norca/norca.wasm
   ```

3. Add the entry below to the daemon's configuration (`daemon.extensions`), with the repositories and tasks you
   want, and start the daemon. The first time a window opens norca's tab, Contour asks you to grant it what its
   manifest declares.

A build from source (`cmake -S . -B build -DWASI_SDK_PREFIX=<wasi-sdk 34 or later>`, see the README's Building
section) leaves the module at `build/wasm/norca.wasm`. The libunicode norca links downloads the Unicode Character
Database at build time; for an offline or distribution build, point `LIBUNICODE_UCD_DIR` at a prepared UCD
directory (the extracted contents of `UCD.zip`, of the version libunicode names) and nothing is downloaded.

## Configuring norca

norca is configured under `daemon.extensions`, with `path` naming the module you installed (above):

```yaml
daemon:
    extensions:
        norca:
            path: ~/.local/share/norca/norca.wasm
            autostart: true
            programs:
                claude: ~/.local/bin/claude
            env_sets:
                claude-work: { CLAUDE_CONFIG_DIR: 'C:\Users\me\.claude-work' }   # elsewhere /home/u/.claude-work
            config:
                worktree_root: ~/worktrees
                models: [opus, sonnet, haiku]
                workers:
                    - { id: claude-work, agent: claude, env_set: claude-work }
                repos:
                    - path: ~/repo/contour
                      forge: github
                      issues:
                          - { source: forge, query: "assignee:@me" }   # GitHub's syntax; on GitLab, free text
                tasks:
                    - { id: fix_ci,         key: f, label: "fix CI",         applies_to: pr,    model: sonnet,
                        prompt: "/contour-workflows:fix-ci {url}" }
                    - { id: address_review, key: r, label: "address review", applies_to: pr,    model: opus,
                        prompt: "/contour-workflows:address-review {url}" }
                    - { id: issue,          key: w, label: "work on issue",  applies_to: issue, model: opus,
                        prompt: "/contour-workflows:work-issue {url}" }
```

Key         | Meaning
------------|------------------------------------------------------------------------------------------------
`path`      | Required. The module to load, `norca.wasm`: a leading `~` is the home directory, and a relative path is taken relative to the directory of the configuration file that declares it.
`autostart` | `true`: start it as the daemon starts. Otherwise it starts when something asks for it, such as its command-palette row.
`programs`  | A map from a program its commands and agent panes run, such as `claude` or `gh`, to the executable to run for it: an absolute path, or one starting with `~/` (on Windows also `C:\…`, `\\server\share\…` or `~\…`, and an `.exe`). Without an entry a program is looked up on the daemon's `PATH`, and a daemon started by systemd or launchd often has one without the user's own bin directories (`~/.local/bin`, a version manager's shims): norca then reports that `claude` is not installed.
`env_sets`  | A map from a set's name to the variables a worker using it runs with, each a [variable a user's set may hold](https://github.com/contour-terminal/contour/blob/master/docs/extensions.md#version-2) and its value. A set's name starts with a letter or digit, then holds letters, digits, `.`, `_` or `-`, at most 64 characters. Checked when the daemon starts: a variable not on the list, or a value of the wrong shape, is logged naming the set and the variable, and the set is kept without it. The consent dialog shows every set with its values, and a changed set asks again.
`config`    | norca's configuration, below. One that does not parse is shown on its tab, one line naming the key, and nothing is read or started until it is fixed.

**On Windows**, write a path in single quotes or unquoted -- `claude: 'C:\Users\me\.local\bin\claude.exe'` -- or
with forward slashes: in double quotes YAML reads `\U` (as in `"C:\Users"`) as an escape and the file does not
load. Claude Code must be its native `claude.exe`: one installed with `npm` is a `claude.cmd` script, which the
host refuses (see [Daemon extensions on Windows](https://github.com/contour-terminal/contour/blob/master/docs/extensions.md#daemon-extensions-on-windows)). A worktree cannot be removed or
renamed while its agent's tab is open, so ending a run closes the tab first.

Its `config`:

Key                   | Meaning
----------------------|------------------------------------------------------------------------------------------
`worktree_root`       | Required. The directory every agent's worktree is made in, created if it is missing. No repository may lie inside it.
`models`              | The models a run may choose. Default `[opus, sonnet, haiku]`. A model with a bracketed variant, such as `opus[1m]`, is refused.
`workers`             | Who runs the tasks, each `{ id, agent, env_set }`: `id` a unique name; `agent` `claude` or `copilot`; `env_set` optional, a set of `env_sets` above, which its tab and every command run for it take their variables from. A task names its worker with `worker` (below). Without `workers` there is one worker, `claude` (agent `claude`, no set), and everything runs as before. A Copilot worker's run shows running until its tab closes and then ends `Closed`; it has no transcript, statistics or board, and takes no permission profile. On Windows it needs a real `copilot.exe`. See norca's README, [Workers][norca-workers], for two Claude Code accounts side by side.
`max_agents`          | The most agents running at once. Default `4`.
`max_agents_per_repo` | The most agents running at once in one repository. Default `2`.
`poll_every`          | How often the forges are asked for the lists. Default `2m`, at least `30s`.
`status_board_after`  | How long an agent runs before norca starts looking for its board, its `STATUS.md`. Default `15m`; `0` never looks, while `b` still shows a board.
`status_board`        | What every agent's system prompt asks of it about its board (Claude Code's `--append-system-prompt`). Default: keep `STATUS.md` at the worktree's root with the `contour-workflows:status-board` skill, current at every state change, never committed. Your own words replace that; `off` asks for nothing.
`plugins`             | The Claude Code plugins the tasks' prompts need, each `{ id: <plugin>@<marketplace>, marketplace: <source> }`. Default: `contour-workflows@contour-terminal` from `contour-terminal/claude-marketplace`. norca asks `claude plugin list --json` whether each one is installed and enabled, and lists the missing ones as problems; the dashboard palette's "install the missing plugins" installs them. `[]` checks for none.
`permissions`         | The permission profile an agent starts with when its task names none, passed to Claude Code as `--settings`. Default `auto`: Claude Code's auto mode on top of `standard`'s rules, so Claude Code decides what needs approval, and the denies of `standard` still hold. If your Claude Code cannot run an agent in auto mode, it decides how the agent runs; `permissions: standard` keeps today's behaviour. `standard`: edits inside the worktree, `cmake`, `ctest`, local `git` (status, diff, log, show, add, commit, switch, rebase, fetch), read-only `gh` and the `contour-workflows` skills need no approval; `sudo`, `rm -rf`, `git push --force` and `git reset --hard` are denied; anything else, pushing and opening a pull request included, still asks. `trusted` is `standard` plus `git push`, `gh pr create` and `gh pr edit`. `ask` leaves every decision to Claude Code's own prompts. Your Claude Code settings still apply beneath the profile.
`quick_replies`       | What the digits answer an agent that asks for a permission with, each `{ key, label, press, then }`: `key` the dashboard's digit, `1` to `9`; `label` what its chip says, at most 40 bytes; `press` the key pressed in the agent's tab, a digit or `esc` (default: `key`); `then` `wait` (default) or `message`, which opens the message box for a reason. Default `1 yes`, `2 yes, don't ask again`, and `3 no, and say why`, which presses `esc` (Claude Code's No moves between 2, 3 and 4 with the menu, while Escape rejects on every one) and opens the message box. The labels are never read from the agent's tab. `[]` turns the chips off.
`keys`                | The navigation keys, each action's list of keys: `{ vim, move_up, move_down, first, last, half_page_up, half_page_down, previous_value, next_value, leave_field, enter_field, close }`. `vim` (default `true`) adds the vim keys to the defaults; `vim: false` keeps only the plain ones. The defaults, plain then vim: `move_up` `up` `k`; `move_down` `down` `j`; `first` `home` `gg`; `last` `end` `G`; `half_page_up` `^u`; `half_page_down` `^d`; `previous_value` `left` `h`; `next_value` `right` `l`; `leave_field` `esc` (while a text field is typed); `enter_field` `enter` `i`; `close` `esc` `q` (`Esc` still closes what is open when `close` is rebound). A list replaces that action's defaults, whatever `vim` says (`move_down: [J, down]` drops `j`); `[]` leaves it without a key, except for `close` and `leave_field`, which must keep one. A key is one printable character (a bare `0` to `9` reads as that digit), `^` and a lower-case letter other than `h`, `i`, `j` or `m` (terminals send those as Backspace, Tab, LF and CR), two characters such as `gg`, or one of `up down left right home end pgup pgdn enter esc tab del`. `leave_field` takes no single character and no two-character sequence such as `gg`, which would type instead. A key is refused when another action or one of the dashboard's own commands already holds it where it acts (`e`, `/`, `w`, the digits, `pgup`; `^u`, `^w`, `^n`, `^p`, and `up`/`down`, which choose in the palette, while typing), and so is a two-character key whose first character is bound alone, or the reverse; an action may keep a key of its own defaults, as `close` keeps `esc`. The problem line names the other holder, as in `keys.close[0]: is already bound: j, also keys.move_down`.
`work`                | The Work view's groups, `{ folded, fold_empty }`. `folded` (default `[everything_else]`) lists the groups the view folds until you unfold them, each by name: `needs_you`, `ready_to_merge`, `in_review`, `no_mr_yet` and `everything_else`. A group named twice counts once, `[]` folds none, and a name no group has is refused. `fold_empty` (default `true`) hides a group with no item; `false` shows its heading with no rows.
`automation`          | Rules that start agents by themselves, `{ enabled, max_agents, rules }`. Each rule is `{ when, task, worker, model, permissions }`: `when` is `pipeline_failed`, `conflicts`, `changes_requested`, `ready_to_merge` (merge requests; a draft matches none) or `no_mr_yet` (a ticket in progress no merge request names), and `task` a task that applies to those items; the rest default as the start dialog's do, and the first matching rule wins. An item that has a run is left alone, and a rule starts on an item again only once it changed (a new head commit, or a new ticket status), and at most twice while the item stays listed. The rules look only at a complete poll's items. At most `max_agents` automatic runs are active at once (default: the workers less one, at least 1), within the top-level limits; the rest wait, shown `⚙ queued`. An automatic run ends by itself once its agent is done, its worktree removed unless it holds work. The rules keep running while no window is attached. The Work view's `auto` chip and the palette switch them; `enabled` (default `false`) is the switch until you turn it. Three refusals in a row pause a rule until the switch goes off and on. The palette's "run a task on this group" starts one task on every free item of a Work group, under the same cap. Without `automation`, nothing starts by itself.
`permission_profiles` | Profiles of your own, or replacements for the built-in ones, each `{ name, extends, mode, allow, deny }`. `extends` names the profile it builds on: it takes that profile's mode unless it sets its own, and that profile's rules followed by its own. `mode` is `default`, `acceptEdits`, `plan` or `auto`; `bypassPermissions` is refused. A rule is a tool, or a tool and its specifier, as Claude Code writes them (`Read`, `Bash(git push:*)`). A profile that extends itself, or one too large for a `--settings` argument, is refused.
`end_done_after`      | How long an agent stays done before norca ends its run, as `e` would: its tab closes and its worktree is removed unless it holds work. The run is listed as completed. An agent that goes back to work, because you answered it, waits the whole time again. Done is a turn that ended with nothing in flight, which the dashboard shows as *waiting for you*: it also covers an agent that asked you a question in plain text, which this ends unanswered. An agent waiting on its own background work or a scheduled wake-up is not done, and shows what it waits for. A task can set its own (below). Default `0`: a done run waits for you.
`finished_retention`  | How long a finished run stays in the Finished list. Default `30d`. Every finished run is also appended, for good, to `agent-runs.jsonl` in the daemon's state directory, with what its agent spent and did.
`repos`               | Required. The repositories, one entry each (below).
`tasks`               | Required. What the dashboard offers to start on an item, one entry each (below).

A duration is a number and a unit, `s`, `m`, `h` or `d` (`90s`, `2m`, `1h`, `30d`), or `0`. A limit of `0` is
refused.

A `repos` entry:

Key      | Meaning
---------|------------------------------------------------------------------------------------------------------
`path`   | Required. The repository's checkout; `~` is the home directory.
`name`   | What the dashboard calls it. Default: the name of its directory.
`forge`  | Required. Where it lives: `github`, which norca reaches with `gh`, or `gitlab`, which it reaches with `glab`.
`remote` | The git remote that points at the forge. Default `origin`.
`base`   | The branch an issue's worktree starts from. Default: the forge's default branch.
`issues` | The searches that list the issues offered for work; none lists no issues. `{ source: forge, query: "<search>" }` searches the repository's forge, with `gh issue list --search`, or on GitLab the issues assigned to you, with `glab issue list --search`: there `query` is free text matched against an issue's title and description, always combined with "assigned to you", and a GitHub qualifier such as `assignee:@me` finds nothing. `{ source: jira, jql: "<JQL>", site: "https://<site>" }` lists Jira's work items (below). A Jira source may add `in_progress_jql`, a JQL: a ticket is in progress (the Work view's *No MR yet*) when it matches `(<jql>) AND (<in_progress_jql>)`, a query run once per poll; without it, when Jira's status category is *In Progress*. A failed query keeps that rule and shows a problem line.

**GitLab.** norca asks `glab` for your open merge requests (`glab mr list --author=@me`), the
project's default branch and, for a forge search, the issues assigned to you, each with `--output json` (on
`glab issue list`, `-F` is `--output-format` and prints no JSON). It checks a merge request out with
`glab mr checkout <n> --branch <branch>`. `glab`'s list carries no pipeline, so per GitLab repository and
poll two more calls, `glab api projects/:id/pipelines?per_page=100&order_by=id&sort=desc` and
`glab api projects/:id/jobs?scope[]=failed&per_page=100`, give each merge request its pipeline and its failed
jobs: the newest pipeline that ran on its head commit or for its `refs/merge-requests/<iid>/head` or `/merge`
ref. Review stays inferred from `detailed_merge_status` (`not_approved`, `requested_changes`, `mergeable`). A
merge request no listed pipeline matches, or every one when the pipeline call fails (with a problem line),
falls back to what `detailed_merge_status` says: `ci_still_running` is pending, `ci_must_pass` failing,
anything else none, and no failing check is named. That status names a single blocker, and it names the
pipeline only when the project requires pipelines to succeed (or auto-merge is set) and no higher blocker,
such as a draft or a conflict, outranks it: a blank CI mark means "not known", not "passing", and
`ci_must_pass` also covers a cancelled, skipped, manual or missing pipeline. Log `glab` in for the host the remote names
(`glab auth status` succeeds; `GITLAB_TOKEN` is passed through); the variables that would point it at another
host or project are withheld (see [The daemon world](https://github.com/contour-terminal/contour/blob/master/docs/extensions.md#the-daemon-world) above).

**Jira.** An issue source `{ source: jira, jql: "<JQL>", site: "https://<site>" }` lists the work items its
JQL finds, through Atlassian's `acli`
(`acli jira workitem search --jql <JQL> --fields key,summary,status,issuetype --limit 100 --json`), which
must be logged in (`acli jira auth status` succeeds). Both keys are required: `site` is an `https://` address
with a host and no path, such as `https://example.atlassian.net`, and each item's link is built from it as
`<site>/browse/<key>`. That is all `site` does: `acli` searches whichever site it is logged in to
(`acli jira auth status` shows it), so the two must match.
`acli`'s search cannot print a ticket's update time, so tickets keep the order the JQL gives them: end it with
`ORDER BY updated DESC` to list the newest first. Tickets a merge request names but no search listed are read
with one more search per poll, `key in (PRJ-1234, …)`, so that every merge request shows its ticket's status.

A `tasks` entry:

Key              | Meaning
-----------------|-----------------------------------------------------------------------------------------------
`id`             | Required. The task's name, unique among the tasks.
`key`            | Required. One printable character, none of the dashboard's reserved keys (the configuration names those when it refuses one). It no longer starts the task: the Work view's start dialog does.
`label`          | Required. What the dashboard calls it.
`applies_to`     | Required. `pr` for a pull request, `issue` for an issue, `topic` for a topic you type in the dashboard (`n`). Without a `topic` task, a built-in one named `topic` uses the text as the whole prompt.
`model`          | Required. The model it runs with, one of `models`; the start dialog can change it.
`prompt`         | Required. What the agent is started with; `{url}` stands for the item's URL and `{key}` for its key -- an issue's Jira key or number, or a pull or merge request's number -- and one of them must be there. A `topic` task's prompt takes `{topic}` for the text instead, and may not use `{key}`; without `{topic}`, the text goes on a line after the prompt.
`worker`         | The worker that runs it, an `id` of `workers`. Default: the first worker. One that names no worker is a problem line, and the first worker runs the task.
`permissions`    | The permission profile its runs start with, over `permissions` above; for example `trusted` for a task that pushes its fix. Default: the global one. On a Copilot worker it is a problem line, and the task is not offered.
`end_done_after` | Its runs' own `end_done_after`, over the global one: a task whose agents rarely ask anything, such as fixing CI, can end itself (`5m`) while the rest wait for you, and `0` keeps its runs waiting whatever the global one says. Default: the global one.
`role`           | `fix_ci`, `resolve_conflicts`, `address_review` or `work_on_issue`: which state the Work view's start dialog suggests the task for (a failed pipeline, a conflict, a reviewer's changes, a ticket). Without it, a task whose `id` is one of these has that role. Any other value is refused.

An action of the extension opens the dashboard from a key binding, and its summary is a status-line segment;
[Version 2](https://github.com/contour-terminal/contour/blob/master/docs/extensions.md#version-2) and [Daemon extensions: what they show](https://github.com/contour-terminal/contour/blob/master/docs/extensions.md#daemon-extensions-what-they-show) have the two
snippets. The binding there is the one to copy:

```yaml
input_mapping:
    - { mods: [Control, Shift], key: A, action: ExtensionAction, extension: norca, id: open }
```

## The dashboard

The dashboard is one screen: the **Fleet** on the left lists your runs, grouped by what they need from you
(NEEDS YOU, WORKING, TO REVIEW, FINISHED), the run that has waited longest first; the **Focus** on the right
shows the selected run, its Board, Transcript or Details tab, the latest of what it said, and the box to write
to it. `w` switches to the Work view, which lists your merge requests and tickets in five groups — Needs you,
Ready to merge, In review, No MR yet, Everything else — with their pipeline, review, conflicts and Jira status;
`Enter` on one opens the start dialog (task, worker, model, permission profile, note). Its groups start folded
as `work.folded` says; a group you fold or unfold keeps your choice over that list, and your folds and the sort
are kept across restarts. In a tab narrower than 100
columns the Focus goes below the Fleet, or, narrower than 60, takes its place while it has the keys. The action
bar lists what applies to the selected row, `Enter`'s action first; `Ctrl+K` or `?` opens the command palette,
which lists every action, those that do not apply dimmed with the reason. It always types its query, `j`
and `k` included; `↑` `↓` or `Ctrl+N` `Ctrl+P` choose, and `Esc` closes it at once, keeping the query.

Key                     | Does, in the Fleet
------------------------|---------------------------------------------------------------------------------------
`↑` `↓` `j` `k`         | move the selection
`Home` `End` `gg` `G`   | select the first or the last row
`Ctrl+D` `Ctrl+U`       | move the selection by half the rows shown
`Enter`                 | the selected row's primary action: write to a live run in the Focus; run a finished one again (the start dialog, or the `n` box for a topic); retry a kept one's removal; unfold a group; on `+ new task`, start a custom task
`Tab`                   | give the Focus the keys
`b` `t` `d`             | show the Focus's Board, Transcript or Details tab
`PgUp` `PgDn`           | scroll the Focus's tab
`←` `→` `h` `l`         | turn the transcript's pages; on the Board or Details, or past the transcript's first or last page, show the tab beside
`n`                     | start a custom task: a box for the text, with the repository, worker and model
`w`                     | show the Work view
`e`                     | end the selected run; asks once
`r`                     | show the selected agent's tab
`o`                     | open the run's link on your machine (`url-open`)
`x`                     | check a kept worktree again
`Del`                   | drop a finished run from the list
`/`                     | filter the runs by text; `Enter` or `Esc` stops typing and keeps the filter, `/` types it again
`z`                     | fold the selected run's group
`Ctrl+K` `?`             | the command palette: every action, and those without a key (refresh the lists, install the missing plugins, the last 24 hours)
`Esc`                   | drop the filter (after the `Esc` that stopped typing it)

In the Focus of a live run the message box has the keys: every printable key types, `Enter` sends, `Alt+Enter`
adds a line, `PgUp` `PgDn` `End` scroll, and `Esc` goes back keeping the draft. The navigation keys (`j` `k`
`gg` `G` `Ctrl+D` `Ctrl+U` `h` `l`, and `q` that closes the last 24 hours) are the defaults of `keys`, and a
task's `key` never takes one from a list. The start dialog shows the item,
the task it suggests and why, every worker with its runs, the model, the permission profile, the worktree and,
with `Ctrl+P`, the agent's exact command line. The dialog opens on its settings: `j` `k` (or `↑` `↓`, `Tab`) move
between them, `h` `l` (or `←` `→`) change one, and `i` types the note, where every letter is text and `Esc` goes
back to the settings. `Enter` on the Note line types the note; anywhere else, and while the note is typed, it
starts the agent. A second `Esc`, or `q`, closes it. No item's agent starts without it. The `n` box opens typing its
text, so typing and then `Enter` starts at once; `Esc` goes to its settings, where the same keys work, and `i`
types the text again. norca's README has the Work view's keys and mouse: [The Work view][norca-work].

## Boards

An agent that keeps a `STATUS.md` at its worktree's root has a board. The Focus's Board tab (`b`) shows it,
rendered as Markdown, with how long ago it was written (`updated 3 min ago`), and reads it again every five
seconds while its run is selected; its task boxes are the run's `▰▱` meter in the Fleet. Once an agent has run
for `status_board_after` norca looks for the file.

Every agent is asked for one: its system prompt carries `status_board`, which by default has it keep
`STATUS.md` with the `contour-workflows:status-board` skill. A system prompt holds for the whole session, as a
request in the first prompt or from a hook does not. With `status_board: off` the agent runs without it. A
task's prompt can still ask for a board in its own words.

A board is read-only and drawn inert: an escape sequence in it is shown as text, a board of more than 64 KiB
is refused with a line saying so, and one that leads outside the worktree through a link is not read. When the
run ends, an untracked `STATUS.md` is removed before the worktree is checked for work, so a board never keeps a
worktree. A finished run has a board only while its worktree was kept; it is read once, as its agent writes no
more, and a board left open when the worktree goes says it was removed when the run ended.

## Transcripts

The Focus's Transcript tab (`t`) shows the Claude Code transcript of a run, agent or finished, 30 entries a
page: the prompts, the agent's
replies, its tool calls and what they returned, each cut at 2 KiB and sanitised. It reads Claude Code's own
session log, so it is there after the run has finished and its worktree is gone, for as long as Claude Code
keeps the log. Each entry shows the time it was written in the local time of that moment, so an entry from
before a daylight-saving change shows the clock as it was then; a time whose offset is not known is shown in
UTC and says so.

While the agent runs, the tab follows it: its last page is read again every five seconds, and the tab stays
pinned to its end until you scroll up (`PgUp`), when a `↓ live` chip shows; `End` returns. `←` `→` turn the
pages.

norca reads the pages through `contour agent transcript`, a command its manifest declares, so the
grant dialog lists it; the daemon runs it as its own executable, so it works where no `contour` is on the
daemon's PATH, as for a .dmg, an AppImage or a launchd agent. It runs on its own too, its times in UTC:

```sh
contour agent transcript --session <uuid> --cwd ~/worktrees/<run>            # page 1, as text
contour agent transcript --session <uuid> --cwd ~/worktrees/<run> --page 2 --json
```

Option            | Meaning
------------------|------------------------------------------------------------------------------------------------
`--session UUID`  | The Claude Code session, a lower-case UUID.
`--cwd DIRECTORY` | The directory the session ran in: the run's worktree. A log is the session's only when at least one of its entries names the directory it was written in, and every one of them lies in `--cwd` or beneath it.
`--page N`        | The page, from 1. Default `1`.
`--json`          | Print the page as JSON, the format norca reads, instead of text.
`--format N`      | The JSON format asked for. This Contour prints format `1` and refuses another: `unsupported transcript format <n>; this contour prints 1`.

The log is looked for as `projects/*/<session>.jsonl` under `$CLAUDE_CONFIG_DIR`, else `~/.claude`. A log
that is a link or not a regular file is refused, and so are two logs of one session in the same directory. A
line the format does not know is counted and skipped, never fatal; the page says how many there were.

## Limitations

- **No agent tabs under Flatpak.** Where the shells run on the host, Contour cannot start a program in a
  directory it holds open, so the dashboard lists the work but cannot start an agent.
- **Claude Code and Copilot.** A worker's agent is `claude` or `copilot`. Only a Claude run reports its state and
  has a transcript (Claude Code's session log), statistics and a board; a Copilot run shows running until its tab
  closes.
- **A worktree stays while its agent runs, on Windows.** It cannot be removed or renamed until the agent's tab is
  closed.

[norca-work]: https://github.com/contour-terminal/norca/blob/master/README.md#the-work-view
[norca-workers]: https://github.com/contour-terminal/norca/blob/master/README.md#workers
