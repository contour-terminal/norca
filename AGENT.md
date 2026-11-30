# C++ Coding Guidelines

- Prefer C++23: `constexpr`, `std::ranges`, `std::format`, `std::expected`, structured bindings
- C-style loops are forbidden; use range-based for loops exclusively
- Use `std::views::iota` and other views for generating and transforming ranges
- Use `std::span` for passing arrays and contiguous sequences
- Use `auto` type deduction to improve readability
- Use `const` correctness throughout (refs, pointers, member functions)
- Mark return values `[[nodiscard]]` where ignoring the result would be a bug
- Document new public functions, classes, structs, and their members using Doxygen style:
  ```cpp
  /// Short description of the function (be concise).
  /// @param name Description.
  /// @return Description.
  ```
- **Header files use the `.hpp` extension.** `.h` is reserved for what is genuinely a C header —
  system and third-party headers and the generated WIT bindings (`src/norca/guest/bindings/`).
  Every header carries `#pragma once`, never an include guard.
- Naming conventions and static-analysis rules live in **`./.clang-tidy`**, the single config for
  the whole tree: it sits at the repository root so every first-party directory resolves to it by
  clang-tidy's normal parent-directory search. There are deliberately no module-local overrides —
  one style, one config. It is the authoritative source and wins over any prose here.
- **Types are `CamelCase`, everything else `camelBack`**, with a leading underscore on non-public
  data members. The exceptions are names the standard library binds to *by spelling* — member
  typedefs (`value_type`, `iterator`, `difference_type`, …), nested `iterator` classes, container
  methods (`begin`, `push_back`, …) and `std::formatter`/`std::hash` specializations. Each such
  name carries a `// NOLINT(readability-identifier-naming)` at its declaration.
- C++ code formatting rules are defined in `.clang-format`; run `clang-format` after changes.
- Use smart pointers for ownership; do not use raw owning pointers
- Do not introduce new third-party dependencies without strong justification
- Do not suppress clang-tidy warnings with `NOLINT` comments; fix the underlying issue

## Design Patterns & Principles

Always aim for a clean software architecture. The following principles are load-bearing and
should be adhered to unless there is a very strong, explicitly justified reason not to. They
came from Contour, where norca was written; some examples below name Contour's classes, and
are there to show the shape of a violation, not to be found in this tree.

### Error handling: `std::expected<T, E>`
Prefer `std::expected<T, E>` for fallible API surface. Give each subsystem its own error enum,
introduced *as the need arises* — do not invent a taxonomy up
front. Chain monadically with `and_then`, `or_else`, `transform`, `transform_error` rather
than nested `if`s. Reserve exceptions for programmer errors (precondition violation, contract
misuse), not for expected, recoverable failures.

### `enum class` over `bool`
**A `bool` in an API is an anonymous enum whose two values are named after their representation
instead of their meaning.** A `bool` parameter, return type, or data member is a finding unless one
of the exceptions below applies; the replacement is a purpose-named `enum class`. The tree's own
`enum class` types are the model to copy.

The parameter case carries all three costs at once:

- **The call site loses the meaning.** `Line::toUtf8Trimmed(true, false)` tells a reader nothing,
  and no amount of careful naming *inside* the function repairs the code that calls it.
- **The compiler stops helping.** `bool` accepts pointers, integers and characters through implicit
  conversion, so an overload taking `bool` can quietly swallow an argument meant for another one,
  and two adjacent `bool` parameters can be exchanged without a diagnostic. An `enum class`
  converts from nothing.
- **A third case rewrites every signature.** When yes/no becomes yes/no/inherit, a `bool` forces a
  signature change and an edit at every call site; an `enum class` gains an enumerator and `switch`
  exhaustiveness names the places that must now handle it — the same argument data-driven design
  makes.

**The shape of the fix.**

- **Name the enum after the decision, not after the type.** Domain words beat `Yes`/`No`
  (`ClusterWidthPolicy::FirstCodepoint`); reserve `Yes`/`No` for a type whose own name already
  reads as the question, as `JumpOver::Yes` and `HighlightSearchMatches::No` do.
- **Give it an explicit underlying type** — `: uint8_t`, as nearly every enum in `src/` already
  does. Order the enumerators so the off/absent/default case is zero. We are inconsistent here
  (some are `{Yes, No}`, others `{No, Yes}`); new enums use zero for
  the negative case so a zero-initialized value still means what the `false` meant.
- **Flags that genuinely combine are a bitmask, not a pile of enums.** Where several booleans are
  truly orthogonal and every combination is legal, the answer is one bitmask type (which is why
  `cppcoreguidelines-use-enum-class` is off: a value fixed by a protocol is a bit position).
- **A strong typedef is the other acceptable shape** where a value must stay boolean in behaviour
  but distinct in type — `using Handled = boxed::boxed<bool, HandledTag>;`. Reach
  for it when the type name supplies the meaning and the two states have no better names.

**Per position.**

- **Parameters.** A defaulted `bool` is the worst form — it shows neither the name nor the value at
  the call site, so prefer two named functions. Two adjacent `bool` parameters are the next worst,
  being silently exchangeable; fix those signatures first.
- **Returns.** A `bool` return is right when the function name *asks the question*: `empty()`,
  `contains()`, `isLineWrapped()`, `hasLineAt()`, the comparison operators. It is a finding when it
  reports success or failure — `captureScreen()`, `loadConfig()`, `tryAddKey()`, `openUrl()`,
  `runDetached()` are all really `std::expected<void, E>`, which carries the *reason* instead of
  discarding it — or when it selects between two named outcomes, which is an `enum class`.
- **Members.** The same test as parameters, plus one more: two or more `bool` members in a type are
  usually a state machine hiding in flags. Where some combinations cannot legally occur, the states
  are one `enum class`, not a set of independent switches.
- **A surviving `bool` reads as a predicate** — `_isVisible`, not `_visible` — so the use site
  still reads as a question.

**When you cannot.** Each of these must be documented at the declaration, with the reason:

- **The parameter is the property** — a setter that exists only to assign a `bool` member which
  itself passed the test above. The narrow carve-out, not a general licence: if the member should
  have been an `enum class`, so should the setter.
- **A signature you do not own** — a standard concept (`std::predicate`,
  comparators), a C callback typedef.
- **Serialization and wire boundaries** — a `Config` field parsed from JSON, a protocol flag. Convert
  at the boundary and keep the `enum class` inside it. `Config`'s public `bool` fields are the
  documented exception; do not open a sweep of the config schema on their account.
- **Generic code with no domain meaning** — a `bool` template argument threaded to `if constexpr`,
  such as a trace switch threaded through a parser.

**Enforcement.** Mostly a review question — *at the call site, can you tell what `true` means
without opening the header?* — because the two checks that would help are off:
`bugprone-easily-swappable-parameters` (adjacent parameters of convertible type) and
`readability-implicit-bool-conversion` (the conversions that let a `bool` overload swallow a
pointer). A clean build therefore says nothing about signatures; enabling either on one module is a
reasonable first move, and what it reports is the finding, not noise. Where a `bool` is
deliberately kept, `bugprone-argument-comment` is enabled via `bugprone-*`, and its
`CommentBoolLiterals` option (off by default) would make `/*asciiHint=*/true` a *checked* comment
rather than a hopeful one — a mitigation, not a substitute for the type.

### Dependency injection
**This is a load-bearing principle, not a nice-to-have.** Anything that
touches I/O, time, randomness, the filesystem, the network, or any other
ambient/global resource is reached through an interface — never through a
concrete type, a singleton, or a free function with hidden state.

### Configuration at construction time
**A constructed object is a usable object.** Everything a class needs to do its job —
collaborators, policy, tuning knobs, limits — is supplied to its constructor and is fixed
thereafter. No `init()`/`setup()` second phase, no default constructor followed by a run of
setters, no static knob poked from elsewhere at startup.

This is the **Complete Constructor** pattern, realized through **constructor injection** and
**immutability**; in C++ it is **RAII** generalized from resources to configuration. What it
forbids is **two-phase initialization** and the **temporal coupling** it creates — a hidden call
order the caller must know, and a not-yet-configured state every method must tolerate.

**Configuration is not state.** This governs how an object is *set up*, not what it does
afterwards. A setter that mutates the domain state the object exists to manage is fine:
`CellProxy::setForegroundColor()` is the cell's data; `InputGenerator::setCursorKeysMode()` is VT
state driven by DECCKM at runtime. A *static* rendering-policy knob written once from `Config.cpp`
— as box drawing's styles once were — is the thing to avoid. Ask: *would two
differently-configured instances be two different objects, or one object in two states?*
Different objects → constructor.

- Omit the default constructor when there is nothing sensible to default to.
- Configuration members are private and have no setter. Prefer this encapsulated immutability
  over `const` members: a `const` member deletes copy- and move-assignment, quietly breaking
  types held in containers or reassigned. `const`/reference members are permitted
  (`cppcoreguidelines-avoid-const-or-ref-data-members` is off) — use them for value types that
  genuinely never need assignment.
- A long constructor is a fact about the *data*, not a reason to add setters: group related
  parameters into a config struct (which data-driven design wants anyway). A builder is for
  genuinely optional, order-independent parameters only.
- Never wire with a global. A `static` setter is post-construction configuration plus unbounded
  scope, no thread-safety, and state leaking between tests.
- Fallible setup belongs in a static factory returning `std::expected<T, E>` — not in a
  constructor that leaves the object half-built.

**When you cannot.** Each of these must be documented at the declaration, with the reason:

- **Live reconfiguration is the feature** — a setting the user changes while the extension runs.
  Pay for the staging it needs only where a user-visible requirement demands it.
- **Externally-driven geometry** — the host decides the page size, not us.
- **Framework-mandated** — a type a framework default-constructs and then fills in.
- **Cyclic wiring** — when A and B must know each other, one `attach`-style call after
  construction is acceptable; a *sequence* of them is not.

**Enforcement.** The mechanical half is automated: `cppcoreguidelines-pro-type-member-init` and
`cppcoreguidelines-prefer-member-initializer` are enabled, so every member is initialized, in the
member-initializer list. The design half is a review question — *how many calls must a caller
make before this object is usable?* The answer must be zero. This is also why it pays off for
testing: a fully-constructed object is built with test doubles in one expression, with no setup
ritual and no half-configured state to reason about.

### Data-driven design
**Behaviour is described by data; code interprets that data.** This is
equally load-bearing and goes well beyond "no magic numbers". The aim is
that adding a flag, a protocol verb, a storage backend, or an error code
is a matter of *adding a row to a table*, not editing logic scattered
across the codebase.

As with DI, **adhere to this unless there is a very strong, explicitly
justified reason not to.** When in doubt, ask: "if a sixth case showed up
tomorrow, how many places would I edit?" If the answer is more than one,
the design is not data-driven enough yet.

### Testability of every code area
**Every code area must be testable, and new code lands with tests.** The core is sans-IO: it is
driven by the replies of the commands it asked the host to run, so a test feeds it recorded
output and reads the commands it asks for next; the view is drawn headlessly and compared with
screen goldens. If something is hard to test, that is a design smell: inject the dependency and
extract the decision, don't skip the test. Aim always to increase coverage.

## Zero-warning policy

**The codebase is warning-free, and a warning is a build break.** Dev and CI builds compile
with `-Werror`, enabled by `PEDANTIC_COMPILER_WERROR` for a top-level build (see
`cmake/PedanticCompiler.cmake`).

- Fix the cause of a warning — never silence it. No `NOLINT`, no `#pragma` mutes, and no
  widening of `-Wno-error=…` without an explicit, justified reason.
- clang-tidy runs in CI over every first-party translation unit; treat its diagnostics the same
  way — fix, don't suppress.

# norca

norca is the agent orchestrator for [Contour](https://github.com/contour-terminal/contour): a
WebAssembly module (`norca.wasm`) that the Contour daemon runs as an extension. Read `README.md`
for what it does and how it is used.

## Layout

- `src/norca/core/` — the sans-IO engine: the model, the parsers, the command catalogue and the
  manifest. No I/O, no clock, no environment; the host performs every effect and hands the result back.
- `src/norca/view/` — the dashboard, drawn with core-cpp's headless terminal UI.
- `src/norca/guest/` — the WebAssembly driver that connects the core and the view to the host's
  `terminal-extensions:daemon` world; `guest/bindings/` is generated by wit-bindgen and committed unedited.
- `contract/` — what norca and Contour agree on, as fixtures both sides run: the manifest-v2 corpus,
  `contour agent` output formats, the host's limits and the Windows path corpus.
  `contract/SOURCE` names the Contour commit these were taken from.
- `wit/daemon/` — Contour's public extension interface. `wit/daemon/SOURCE` names the Contour commit.
- `harness/`, `tools/` — the parse benchmark harness and the tool that prints the manifest.
- `scripts/` — the lint gates CI runs (see below).
- The sources include each other as `<norca/core/X.hpp>`; `src/` is the include root. norca includes
  nothing of Contour's sources.

## Building and testing

    cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug
    cmake --build build
    ctest --test-dir build

`norca_test` is the whole unit suite. `NORCA_GUEST=ON` also builds `norca.wasm` and needs a wasi-sdk
(`WASI_SDK_PREFIX`); see `README.md`. Spell `std::views::enumerate` as `core::views::enumerate(xs)`
(core-cpp's `<core/Utils.hpp>`, an unsigned index, function-call form): not every standard library has it yet.

## The guest is a freestanding C++ subset

`src/norca/{core,view,guest}` are also compiled for `wasm32-wasip1` with `-fno-exceptions
-fno-rtti` and no OS access: no exceptions, no RTTI, no threads, no host streams, no locale, no
ambient clock, randomness or environment. `scripts/check-guest-portability.py` enforces it, one
rule per row, so a violation fails on the host build too. Every fallible API is a
`std::expected`, which the guest needs anyway.

## Lint gates

Each is a script CI runs and that runs locally, from the repository root, with no build:

- `scripts/check-guest-portability.py` — the guest subset above.
- `scripts/check-fixture-privacy.py` — recorded fixtures name no person, machine or credential.
- `scripts/check-include-budget.py` — headers that must stay light (`scripts/include-budget.txt`).
- `scripts/check-no-threaded-fork.py` — no `fork()` in a process that runs threads.
- `scripts/check-windows-macro-identifiers.py` — no identifier the Windows SDK defines as a macro.
- `scripts/check-includes.sh` — no quoted `#include "..."` in C++ sources.
- `clang-format --Werror --dry-run`, `typos`, `editorconfig-checker`, and clang-tidy over every
  first-party translation unit.

Each Python gate has a `--self-test` that checks it against inline fixtures.

## Workflow

- Run `clang-format` on the C++ you change. Never reformat `src/norca/guest/bindings/`.
- Zero-warning policy is non-negotiable: the build is clean under `-Werror`, and so is clang-tidy.
- Changes land with tests; run `ctest --test-dir build` before you call it done.
- A change to `contract/` or `wit/daemon/` follows Contour, which owns both: re-copy from Contour and
  update the `SOURCE` file to the Contour commit; never edit them here alone.
- Commits carry a `Signed-off-by` trailer; no AI attribution trailers.
