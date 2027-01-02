# CC Companion

An open-source logger and award companion for the
[3905 Century Club](https://3905ccn.org) nets, written in C++23 with Qt 6 for
Linux, Windows and macOS.

**Status: early development.** The application opens an empty window; a
command-line program, `cccompanion-import`, imports contacts, award claims
and QSL card images from ccLogger. There are no releases yet.

## Planned for version 1

- Contact entry built around the 3905 nets
- Import of an existing ccLogger log, including award claims and QSL card images
- Claim planning for the 100-Point award levels and General WAS
- A live net view that reads NetLogger's public data service
- Award application PDFs with card images

CC Companion is an independent project. It is not affiliated with or endorsed
by the 3905 Century Club, ccLogger or NetLogger.

## Building

Requirements: CMake 3.20 or later, a C++23 compiler (GCC 13+, Clang 16+,
MSVC 2022+), and Qt 6 (Core, Widgets, Network, Sql, Test) with the SQLite SQL
driver.

```bash
git clone --recursive https://github.com/NF0T/CCCompanion
cd CCCompanion
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

The program is built at `build/bin/CCCompanion`. In a clone made without
`--recursive`, run `git submodule update --init` first.

Contributors: run `git config core.hooksPath .githooks` once per clone. It
enables a check that keeps logs and card images out of commits.

## License

GPL-3.0-or-later. See [LICENSE](LICENSE).
