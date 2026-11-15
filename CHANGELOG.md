# Changelog

All notable changes to this project are documented here. The format loosely
follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/) and the project
uses [Semantic Versioning](https://semver.org/).

## [0.1.0] — 2026-11-15

First runnable version: compare two folder trees, see what differs.

### Added

- **Desktop UI** (Qt Widgets, dark theme): two path inputs with browse buttons,
  swap, compare, refresh, compare-mode selector and "only show differences".
  Two side-by-side trees share one model so rows stay aligned, and vertical
  scrolling and expansion are mirrored between them.
- **Core engine** (`SuperCompare::core`, no Qt dependency): directory
  enumeration, path pool, include/exclude rules and the tree builder.
- **Three compare modes**: fast (size + mtime, the default), time only, and
  content (byte comparison of same-size files).
- **Status model**: same, different, newer, older, left-only, right-only and
  error, with directory status aggregated from the subtree so a collapsed folder
  still shows that something below it changed.
- **CLI**: `supercompare-cli --left A --right B [--mode] [--exclude glob]
  [--list] [--exit-code]`, usable in scripts and CI.
- **Tests**: 32 cases covering path ordering, the filter grammar, the path pool
  and end-to-end scans against real temporary directories.

### Measured

- 102,100 entries scanned in 0.26 s (warm cache, NVMe) against a 2 s budget for
  100k files.

### Notes

- Enumeration is single-threaded in this version; the interface already carries
  the thread count and the work-stack structure needed to parallelise it.
- Content mode has no progress reporting yet.
