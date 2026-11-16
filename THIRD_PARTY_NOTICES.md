# Third-Party Notices

SuperCompare is licensed under the [Apache License 2.0](LICENSE). It also uses
or may use third-party software, assets and fonts, each governed by its own
license.

This file is the authoritative inventory. Apache-2.0 (Section 4) and most other
permissive licenses require that we keep their copyright and attribution
notices intact and pass them on to anyone we distribute a build to.

## Current inventory

| Component | Version | License | Upstream | How it ships | NOTICE required |
| --------- | ------- | ------- | -------- | ------------ | --------------- |
| Qt (Core, Gui, Widgets) | 6.8.3 | LGPL-3.0 (dynamic linking only) | https://www.qt.io/ | runtime DLLs next to the executable | no, but the LGPL text ships with the build and Qt stays replaceable |
| pugixml | 1.16 | MIT | https://github.com/zeux/pugixml | vendored in `third-party/pugixml` | no |
| miniz | 3.1.2 | MIT / public domain | https://github.com/richgel999/miniz | vendored in `third-party/miniz` (zip reading for xlsx) | no |

Development-only, never distributed, so deliberately absent from the table:
Catch2 v3.7.1 (BSL-1.0), fetched by CMake at configure time.

Qt is linked **dynamically** and never modified: the LGPL permits that for a
work under any license, provided recipients can replace the Qt libraries. The
Windows package ships Qt's own DLLs, its license file and a written offer
covering the corresponding sources.

## How to add an entry

Every dependency that ends up in a distributed build — runtime libraries,
vendored source, icons, fonts, sample/test data, code generators whose output we
ship — gets a row:

| Component | Version | License | Upstream | How it ships | NOTICE required |
| --------- | ------- | ------- | -------- | ------------ | --------------- |
| _example_ | 1.2.3   | MIT     | https://… | runtime dep  | no              |

Rules:

1. **Record it in the same PR** that introduces the dependency. A dependency
   merged without an entry is a licensing bug, not a documentation gap.
2. **Copy `NOTICE` text verbatim** into [NOTICE](NOTICE) under *Additional
   attributions* when the upstream ships one (e.g. Apache-2.0 projects).
3. **Keep the upstream license text.** Store it under
   `third-party/<component>/LICENSE` if the license is not already reproduced by
   our package manager's license bundle.
4. **Vendored code keeps its original headers.** Never strip a copyright header
   or an SPDX identifier from copied code.

## Licenses we accept

Accepted for dependencies and vendored code: `MIT`, `ISC`, `BSD-2-Clause`,
`BSD-3-Clause`, `Apache-2.0`, `Zlib`, `Unlicense`, `CC0-1.0`, and
`MPL-2.0` (file-level copyleft, acceptable if we do not modify those files).

Requires review before use: `LGPL-2.1`, `LGPL-3.0` (dynamic linking only),
`EPL-2.0`, `CDDL-1.0`, `CC-BY-4.0` (attribution obligations), and anything
marked "non-commercial" or "research only".

**Not permitted**, because they would make the Apache-2.0 grant impossible to
honour for downstream users: `GPL-2.0`, `GPL-3.0`, `AGPL-3.0`, `SSPL-1.0`,
`BUSL-1.1`, `Commons-Clause`, and code copied from Q&A sites published under
`CC-BY-SA` (e.g. Stack Overflow).

## Generating a dependency list

Use the tool for the stack once it exists, and diff its output against this
file before every release. Examples:

| Stack | Command |
| ----- | ------- |
| npm / pnpm | `pnpm licenses list --prod` |
| Rust | `cargo install cargo-license && cargo license` |
| Python | `pip-licenses --format=markdown` |
| Go | `go-licenses report ./...` |
| .NET | `dotnet-project-licenses -i <project>` |

## When we ship a build

Every distributed artifact — installer, portable archive, app store package,
container image — must carry `LICENSE`, `NOTICE` and this file, and the product's
*About* dialog must be able to display them. Shipping the binary without them is
the most common way an Apache-2.0 project falls out of compliance.
