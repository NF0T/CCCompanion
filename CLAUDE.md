# CLAUDE.md — CC Companion

Developer guide for Claude Code and human contributors.

## Project overview

CC Companion is a cross-platform logger and award companion for the 3905
Century Club nets, written in C++23 with Qt 6. It replaces ccLogger. It is a
separate application from [NF0T Logger](https://github.com/NF0T/NF0T-Logger),
with a different purpose; the two exchange contacts only through ADIF.

Status: the logbook database and the import of a ccLogger log (contacts, claims
and card images) exist; the import has only a command line so far, and the
window is still empty. Update this file as modules land.

## Personal data stays out of the repo

Never commit a real log, QSL card images or any ccLogger data file, and never
paste real log rows into issues, PRs or docs. They hold other operators' names
and addresses, and git history keeps them.

- Tests use made-up calls and contacts.
- Tests against a real log take its path at run time and are skipped when it
  is not given. CI never has one.
- ccLogger folders are only ever opened read-only.
- Enable the guard once per clone: `git config core.hooksPath .githooks`.
  CI repeats the check. An app asset the guard refuses needs an exception in
  both `.gitignore` and `.githooks/check-no-data.sh`.

## Build and test

```bash
git submodule update --init
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

Set `QT_QPA_PLATFORM=offscreen` to run the tests without a display. Windows
builds use MSYS2 UCRT64; macOS builds use Homebrew Qt.

## Source layout

```
libs/nf0t-core/     Git submodule: shared ADIF, callsign, grid, band plan and lookup code
src/app/            main() of the app and of cccompanion-import
src/database/       Logbook file, migrations, SQL helpers
src/logbook/        Contact types and ContactStore, the only code that writes contacts
src/migrate/        Reading ccLogger's Paradox tables and importing its log
src/ui/             Main window and widgets
tests/              Qt Test executables, one per component
.githooks/          Personal data guard
```

Everything except `src/app/` is in the `cccompanion-lib` target, which the tests
link.

## Architecture rules

**The app owns its database schema.** Its tables, migrations and version table
live in this repo. Do not use nf0t-core's `qsos` table or its SQL backends:
their unique key cannot hold several records made from one radio contact.

**Own calls and applicants.** One exchange on the air can produce several
contacts: one per own call (personal, club, special event) and per state on a
state line. They are linked in a `contact_group`. Award claims belong to an
`applicant` (a person or a club), never to a callsign: a person's former calls
share their history, a club has its own, and special event calls have none.
The database enforces this, and the no-reuse rule within each `reuse_group` of
awards (all Points levels are one group, Certificate Hunter another).

**Data folder:** `logbook.db`, its backups and the card images (`cards/`) are
together in `AppLocalDataLocation`. The logbook stores image paths relative to
that folder, so it can be moved. On Windows that is the Local folder, not
Roaming, which some networks copy at every sign-in.

**The ccLogger import** adds contacts it has not imported before and never
changes one that is already in the logbook. It imports everything or nothing;
card images are a second step, which also works for contacts imported earlier.
What it cannot interpret is kept in `import_record.original` and listed in
`review_item`; it never guesses. Try it on a scratch folder, outside the repo:
`cccompanion-import <ccLogger folder> --into <scratch folder> --call <your call>`.

**Schema changes** are always a new migration. Never alter an existing one.

**Database operations** return `std::expected<T, QString>` and are marked
`[[nodiscard]]`. Never throw from database code.

**Changing nf0t-core:** never commit library changes from this repo. Open a PR
to `NF0T/nf0t-core`, tag it, then open a PR here that moves the submodule to
the tag. Never point the submodule at an untagged commit. Shared code must not
constrain either app.

**Credentials** go in the system keychain, never in plain settings.

## When to add a test

Before committing a test, ask: **"What would the operator lose if this
broke?"** Commit it only if the answer is one of these:

- The app crashes, or contacts cannot be logged.
- Contacts, claims or card images are lost, corrupted or imported wrongly,
  including damage that shows only later.
- An award application is wrong: a claim that breaks the club's rules, or a
  valid one refused.
- Personal data or credentials leak.

Everything else gets no committed test: layout, wording, refactors, leftovers
nobody would notice, and edge cases an operator would barely see. A bug fix or
review finding does not need one just because it is a fix.

- **Throwaway checks are welcome.** Write whatever proves the change, run it
  locally, say in the PR what was checked, and do not commit it.
- **Extend an existing test first.** One case per risk, not one per branch or
  finding. Add a test program only for a new component that meets the bar.
- **Keep test code smaller than application code.** If `tests/` is catching up
  with `src/`, trim it before adding more.
- **nf0t-core's tests stay in nf0t-core.** Its own CI runs them, so they are off
  here. To build them locally: `-DNF0T_CORE_BUILD_TESTS=ON`.
- **When a committed test guards a rule,** break the rule on purpose once and
  see the test fail.
- **Never weaken or delete a test just to get a PR through.**
- **Reviewers use the same bar:** do not ask for a test below it, and ask for
  the removal of any that are.

## Workflow

- Branch off `develop`; PRs squash-merge into `develop`.
- A release is a merge commit from `develop` to `main`. Never merge to `main`
  for any other reason without being asked.
- Linux and Windows checks are required on both branches.
- macOS runs but is not required while GitHub is short of Mac runners. Do not
  wait for it. When it is red, find out why: a job that never got a machine can
  be ignored, a build or test failure cannot. Before a release, look for a
  recent pass; without one, the release notes say macOS is untested. Make it
  required on `main` again when the shortage ends.

## Code conventions

- C++23, `CMAKE_CXX_EXTENSIONS OFF`: no GNU or MSVC extensions
- No `M_PI`; use `std::numbers::pi`
- Qt signal/slot syntax: always new-style (`&Class::signal`)
- `QStringLiteral` for string literals used with Qt APIs; `tr()` for UI text
- Comments explain *why* when it is not obvious, never *what*
- Every source file starts with `// SPDX-License-Identifier: GPL-3.0-or-later`
