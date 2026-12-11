<img src="docs/images/appicon.png" width="72" alt="SuperCompare icon">

# SuperCompare

English | [简体中文](README.zh-CN.md)

A cross-platform file and folder comparison tool: side-by-side diffs, directory
trees, and the keyboard-driven workflow people expect from a dedicated diff
utility.

> **Status: pre-alpha.** Scaffolding, CI and the toolchain are in place;
> feature work is underway.

![Folder comparison in v0.1](docs/images/v0.1-folder-compare.png)

*V0.1: two folder trees side by side — differing rows in red, left-only in
blue, right-only in purple, newer in amber, with counts in the status bar.*

## Why

Graphical diff tools on the market are either proprietary and paid, or limited to
what an editor's built-in diff view can do. SuperCompare aims to be a fast,
scriptable, native desktop comparison tool with a permissive license, so it can
be used and embedded freely by other projects.

The flagship scenario is **comparing tabular files (CSV / Excel)**: columns may
be reordered, rows added or removed — what you need to see is *which row, which
column, changed from what to what*, not a whole row smeared red.

## Roadmap

- [x] **M0** Scaffolding, theme tokens, folder scan with quick compare (size + mtime)
- [x] **M1** Content compare, per-file sync with preview and Recycle Bin, ignore rules, CLI sync
- [x] **M2** Text diff detail window: patience line diff, character highlighting, F7 navigation
- [x] **M3** CSV / XLSX table compare: column mapping by header, key-based row alignment, cell-level diff
- [x] **M3.5** Start page and recent comparisons with mode/rules restored
- [x] **M3.6** Drag two folders or two files onto the start page to compare
- [x] **M3.7** Shortcut system with an F1 cheat sheet, and an About dialog that shows the license and third-party notices
- [x] **M4a** Legacy `.xls` (BIFF8) reading, compared like any other spreadsheet
- [ ] **M4b** Streaming xlsx backend, installer package
- [ ] **M3** CSV / XLSX table compare: column mapping, row alignment, cell-level diff
- [ ] **M4** Streaming xlsx backend, `.xls`, installer with About page
- [ ] Later: three-way merge, binary and image comparison

## Building

Requirements: CMake 3.24+, a C++20 compiler. Qt 6.5+ is only needed for the
desktop UI; the CLI, the core library and the tests build without it.

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release \
      -DCMAKE_PREFIX_PATH=<path-to-qt-kit>
cmake --build build
ctest --test-dir build --output-on-failure
```

On Windows the helper scripts install everything user-scoped (no administrator
rights):

```powershell
.\scripts\setup-dev.ps1      # CMake, Ninja, Qt 6.8 via aqtinstall
. .\scripts\env.ps1          # put them on PATH for this shell
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release `
      -DCMAKE_PREFIX_PATH=D:\Qt\6.8.3\mingw_64
cmake --build build
```

### Running

```bash
supercompare-cli --left path\to\v1 --right path\to\v2 --list
SuperCompare.exe --left path\to\v1 --right path\to\v2
```

`supercompare-cli --exit-code` returns 1 when the trees differ, which makes it
usable in scripts and CI.

## Design

The base design — scope, architecture, engines, UI tokens, performance
budgets and milestones — lives in [docs/DESIGN.md](docs/DESIGN.md). It is a
living document; architecture decisions that are hard to reverse get recorded
there with their rationale.

Implementation-level detail for the core engines — data layout, stage
pipeline, decision tables, test plans — is in
[docs/DESIGN_CORE.md](docs/DESIGN_CORE.md).

Settled UI structure decisions — window model, compare modes, sync flow,
progress and pause — are in [docs/DESIGN_UI.md](docs/DESIGN_UI.md).

## License

SuperCompare is licensed under the **Apache License, Version 2.0**. See
[LICENSE](LICENSE) for the full text.

Copyright 2026 江忠毅 (Jiang Zhongyi).

You may use, modify and redistribute this software, including in commercial and
closed-source products, provided you keep the copyright and license notices
intact and state significant changes you made. The license also includes an
express patent grant (Section 3).

- Attribution requirements and trademark notices: [NOTICE](NOTICE)
- Third-party components and their licenses: [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md)

## Trademarks

This is not an Apache Software Foundation project. "Apache" and the Apache
feather logo are trademarks of the ASF and are not used in this project's name.

"Beyond Compare" is a trademark of Scooter Software, Inc. SuperCompare is an
independent project and is not affiliated with, endorsed by, or sponsored by
Scooter Software. Functional comparisons to other diff tools are descriptive
only.

## Contributing

See [CONTRIBUTING.md](CONTRIBUTING.md). Commits must be signed off under the
[Developer Certificate of Origin](https://developercertificate.org/).
