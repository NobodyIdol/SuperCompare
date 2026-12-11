# Changelog

All notable changes to this project are documented here. The format loosely
follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/) and the project
uses [Semantic Versioning](https://semver.org/).

## [0.23.0] — 2026-12-11

The interface now speaks three languages, and a fourth can be a single file.

### Added

- **帮助 › 语言** lists every installed language pack — 简体中文, 繁體中文,
  English — and switches immediately, without restarting: open windows, the
  start page and the folder trees retranslate in place. The choice is stored in
  `QSettings`; "跟随系统" (the default) re-evaluates the OS language on every
  start.
- **Language packs are data, not code.** A pack is one JSON file mapping a
  stable key to its text, so adding a language needs no build and no Qt
  tooling: drop `<id>.json` into `%LOCALAPPDATA%\SuperCompare\i18n\` and it appears
  in the menu, with untranslated keys falling back to Chinese instead of
  showing blanks. The menu's "打开语言包文件夹…" creates the folder and writes a
  bilingual README with the format and an example.
- `scripts/check-i18n.ps1` guards the whole thing: it fails when the code asks
  for a key no pack defines, when a pack's key set or `%1` placeholders differ
  from the reference, or when a user-visible Chinese literal is left in the
  interface sources. `-Pack <file>` checks one file for a translator.
- `--diagnose` now prints the active language, every discovered pack with its
  source and key count, broken packs with the reason, and the Qt catalogue in
  use.
- `--language <id>` starts the application in that language for one run without
  changing the stored choice. It applies to the windows that already exist, so
  it takes the same path the menu takes — which is what makes the live switch
  script-testable (`SuperCompare.exe --left A --right B --language en`).

### Changed

- every user-visible string moved into a pack; the interface layer no longer
  contains a single Chinese string literal.
- the default language follows the system locale (Traditional Chinese for
  `zh_TW`/`zh_HK`/`zh_MO`, Simplified for other Chinese, English for everything
  else) instead of always starting in Chinese.
- sync failures and update failures are now reported as **codes** from the
  engine and the kernel; the interface composes the sentence in the user's
  language, so `logs/update.log` keeps stable English keywords.
- the packaged build now ships the two Qt catalogues (`qtbase_zh_CN.qm`,
  `qtbase_zh_TW.qm`) under `ui-pack/i18n/qt/`, so Qt's own message-box buttons
  and line-edit menus follow the chosen language too.

## [0.22.3] — 2026-12-11

A failed update is written down no matter how it was started.

### Changed

- **`logs/update.log` moved into the updater**, so a check or download that
  fails inside 帮助 › 检查更新 is recorded too — previously only the launcher's
  own startup and `--check-update` / `--update-now` wrote to it. A failed check
  logs its reason, and a staged update logs the version it staged.

## [0.22.2] — 2026-12-11

The first real HTTPS update crashed while downloading; this fixes it.

### Fixed

- **`abortCurrent()` dereferenced a null reply.** It called `abort()` before
  clearing the reply it owned; `abort()` emits `finished` synchronously, that
  handler already cleared the member, and the next line used the null pointer —
  an access violation whenever a download timed out. The handlers now capture the
  reply they belong to and `abortCurrent()` clears the member first, so a
  re-entrant handler sees "not current" and returns.
- **The timeout was a total budget, not a stall timeout.** A slow but working
  link was killed 20 s into a 1.3 MB download. Every received chunk now restarts
  the timer, and only 20 s of silence fails the transfer.

## [0.22.1] — 2026-12-11

A mirror that answers for the manifest but not for the artifact no longer stops
an update.

### Fixed

- the artifact download now falls through to the next configured source when a
  request fails, instead of giving up on the first mirror. The manifest was
  already retried across sources; the download was not, so a mirror that served
  `latest.json` and then dropped `ui-<version>.zip` made the update fail even
  though another source had it. The download restarts from the beginning so the
  SHA-256 still covers the whole file.

## [0.22.0] — 2026-12-11

The update feed is signed.

### Security

- **`latest.json` is signed with RSA-3072 / PKCS#1 v1.5 (SHA-256)** and the
  launcher verifies it with Windows CNG before reading a single field — the
  repository carries no cryptography of its own. A feed without a signature, or
  with one that does not match, is refused with a clear message instead of being
  downloaded. `SUPERCOMPARE_ALLOW_UNSIGNED_FEED=1` exists for local development
  and is never set by a shipped build.
- `scripts/make-signing-key.ps1` generates the key pair: the private key stays
  outside the repository (GitHub secret `SIGNING_KEY`), the public key is
  compiled into the launcher. Rotating it means shipping a new launcher, so the
  private key must be backed up.
- The release workflow refuses to publish when the secret is missing, so an
  unsigned feed cannot be released by accident.

### Changed

- `package.ps1` takes `-SigningKey` and writes `latest.json.sig`; the release
  uploads every file in `dist/packages` instead of a fixed list.

## [0.21.1] — 2026-12-11

Updates leave a trace.

### Added

- **`logs/update.log`**: the launcher appends what it did with a staged update —
  applied a version, rolled back because the new module never confirmed itself, or
  refused for a stated reason — and `--check-update` / `--update-now` append their
  result. The file rotates at 1 MB, keeping one previous copy, so a failed update
  can be diagnosed from a file the user can send instead of a screenshot.

## [0.21.0] — 2026-12-11

The update loop closes: the kernel can check a feed, download the interface
package, verify it, stage it, swap it in on the next start — and roll it back if
the new module never comes up.

### Added

- **`--check-update` and `--update-now`**: headless entry points that print one
  line and exit, so the loop is scriptable and testable without clicking.
- **The kernel's updater** (`src/updater`): fetches `<source>/latest.json` from
  the configured sources (a directory or an https URL), picks the newest module
  this kernel can run, downloads it while hashing, verifies size and SHA-256, and
  stages it. A source list means a mirror is a configuration change, not code.
- **Install on the next start, with rollback**: the launcher applies a staged
  update before the module is mapped, keeping the previous version and ui-pack
  aside until the new module has loaded. A version that never confirms itself is
  rolled back on the following start.
- **帮助 › 检查更新**: shows the offered version, size and release notes,
  downloads with a progress bar, and offers to restart when the update is staged.

### Changed

- `package.ps1` publishes the interface artifact with the API's version range
  (`0.0.0`–`9999.0.0`) rather than its own build number, and records the kernel
  `api` per artifact: compatibility is the API plus Qt's build key, not the
  release number, so a newer module can serve an older kernel.

### Notes

- Signing is still missing: the feed carries `signature: null` and a download is
  verified against the feed's SHA-256 only. Ed25519 comes before the repository
  goes public.

## [0.20.0] — 2026-12-11

An update feed the kernel can read: what a release is, which artifact fits this
installation, and what it must hash to.

### Added

- **A feed model** (`src/updater/`): `latest.json` is parsed and validated
  strictly — schema, artifact kind, version ranges, Qt, toolchain, size and a
  64-character SHA-256. A feed that cannot be fully understood is refused rather
  than half-applied.
- **Version comparison that is numeric**, so `0.9.9 < 0.10.0`, and that rejects
  anything which is not three numbers; a qualifier cannot smuggle in a version
  that sorts as text.
- **Interface selection**: given the kernel version, Qt and toolchain, the
  newest interface artifact whose kernel range matches is the one offered. A
  module built for another Qt is never offered, because it would be refused at
  load time anyway.

### Notes

- Downloading, verifying, the atomic switch and rollback are the next step; the
  library and its tests exist so that step has a shape to fill.

## [0.19.0] — 2026-12-11

The window is a plugin now: a small launcher owns the process, and everything the
user sees ships as `ui/<version>/supercompare_ui.dll` — the piece a future update
can replace on its own.

### Changed

- **The application is split into a launcher and an interface module.**
  `SuperCompare.exe` creates the QApplication, resolves the command line and loads
  the newest compatible `supercompare_ui.dll`; windows, menus, views and the theme
  live in the module. Qt checks the module's build key (Qt version, compiler,
  architecture) before loading it, and the launcher checks the API version after,
  so a module from another build is refused instead of crashing.
- **The interface module links the engine statically.** `std::string` and C++
  exceptions never cross a DLL boundary, which keeps the split from turning into
  the usual Windows ABI trap. The cost is that a module carries its own copy of
  the engine; the shipped interface and engine are always built together.
- **`version.hpp` is header-only**, so the launcher, the module and the CLI all
  report the same version without any of them linking the engine.
- `scripts/package.ps1` now lays the module out under `ui/<version>/` and
  publishes `ui-<version>.zip` (module + ui-pack) next to the full package, so the
  small artifact an update needs already exists.

## [0.18.0] — 2026-12-11

The replaceable part of the installation is a real directory now, and a script
turns a build into something an updater can hand out.

### Added

- **The ui-pack carries the icons and the legal texts**, not just the style
  sheet. Icons, the Apache-2.0 text, the NOTICE and the third-party inventory all
  resolve the same way: the copy under `<exe>/ui-pack/` wins, the copy embedded in
  the executable is the fallback. Replacing the pack changes what the application
  shows without a rebuild. The executable's own icon is the one exception,
  because Windows resolves it at link time.
- **A translation hook**: a ui-pack may ship `i18n/<locale>.qm` and the
  application installs it at startup. Nothing is translatable yet — the strings
  are still literals — so this is the slot they will move into.
- **`--diagnose` lists every pack file it resolved**, so "the pack took effect"
  can be checked with one command.
- **`scripts/package.ps1`** stages the install tree (`dist\SuperCompare`), runs
  `windeployqt`, and writes `full-<version>.zip` plus a `latest.json` feed with
  the schema, size and SHA-256 of every artifact and the release notes taken from
  this file. Signing is the only piece still missing.

## [0.17.0] — 2026-12-11

One version number, and a style sheet that ships beside the executable.

### Added

- **`--diagnose`**: prints the version, the Qt/build toolchain and which copy of
  the ui-pack the application actually loaded, then exits without showing a
  window. A support request can ask for that output instead of guessing which
  build is installed.

### Changed

- **The version is defined once**, in `version.hpp`. CMake reads it for
  `project(VERSION)` and the window titles, `--diagnose` and the About box all
  use the same source, so a build cannot ship two different version numbers.
- **The style sheet is data now**: it moved from `theme.cpp` into
  `src/ui-pack/theme/base.qss`. The copy under `ui-pack/` next to the executable
  wins and the embedded one is the fallback, so changing the look no longer
  needs a rebuild — the first step towards shipping UI updates without
  reinstalling the application.

## [0.16.0] — 2026-12-10

A day theme, and a menu to switch it.

### Added

- **A light theme** for daytime use: warm pale-yellow surfaces, white panels and
  a golden accent. Text drawn on the accent is dark brown, because white on
  yellow is unreadable.
- **主窗口 › 主题** menu with **主题切换** (flips between the dark and the day
  theme) and a checkable **跟随系统** that follows the OS colour scheme, including
  live changes while the application is running.
- The choice is stored in `QSettings`, so the next launch starts in the same
  theme.

### Changed

- Theme colours are now runtime tokens instead of compile-time constants, and
  the widgets that used to bake them into local style sheets (tab bar, history
  pane, detail header, recent list) read them from the shared style sheet, so a
  switch repaints the whole application.

## [0.15.0] — 2026-12-09

Detail comparisons are tabs now, like a browser.

### Changed

- **Double-clicking a file opens a tab**, not a separate window. The main
  window's centre is a tab strip whose first tab is 文件夹对比 (never closable);
  each detail comparison gets its own tab, titled with the file name.
- Double-clicking the same pair again focuses the existing tab instead of
  loading the files twice. Tabs can be dragged to reorder, and closing the last
  detail tab returns to the folder comparison.
- `Ctrl+W` closes the active tab and only closes the window when the folder
  comparison is active; `Ctrl+Tab` / `Ctrl+Shift+Tab` move between tabs. Both
  bindings are in the shared shortcut table, so F1 lists them.
- Comparing two files from the start page still opens a standalone detail
  window, which reuses the same widget.

## [0.14.1] — 2026-12-09

### Fixed

- **滚动联动 only linked vertical scrolling.** With 滚动联动 checked, dragging
  one side's horizontal bar left the other side where it was, so a long line or
  a wide table showed different columns of the same row. Both scroll bars now
  mirror in both directions for the text view and the table view, and unchecking
  the switch stops both axes again. The checkbox tooltip says so too.

## [0.14.0] — 2026-12-05

Recent comparisons, one shortcut away.

### Changed

- **文件 › 对比文件…** is gone. File pairs still come from the start page's
  新建对比, which has chosen the comparison type since 0.13.
- **文件 › 历史对比 (Ctrl+H)** toggles a right-side panel with the recent
  comparisons, grouped by 今天 / 昨天 / 本周 / 更早. One click opens that
  comparison in another window with its saved mode and ignore rules.
- The panel follows the same SessionStore as the start page, so a comparison
  appears as soon as its scan succeeds; entries whose paths disappeared are
  dimmed and cannot be opened.

### Added

- The history panel has its own close button, a `共 N 条` count, and the menu
  action stays checked while it is open.

## [0.13.0] — 2026-12-05

One 新建对比 button, one picker, and the left side decides the type.

### Changed

- **新建对比 now decides the comparison type from the first pick.** The separate
  **对比文件** button is gone. The picker lists folders and files together: pick
  a folder on the left and the right picker lists folders only; pick a file and
  it lists files only. Two folders still open the folder comparison, two files
  still open the detail window.
- The right folder picker opens in the left folder's parent with the left folder
  selected, so comparing sibling versions (`v1` / `v2`) is a single click.
- **关于** is no longer on the start page. The dialog stays under
  **帮助 › 关于** in the comparison window, so the license and third-party
  notices are still one click away.

### Added

- **An Explorer-style path picker** for 新建对比: back/forward history and a
  breadcrumb address bar that accepts a typed path, name search, a navigation
  pane with 快速访问 and 此电脑 (with real drive labels), a sortable details list
  (名称 / 修改日期 / 类型 / 大小), 新建文件夹, and a status bar that shows the item
  count and the current pick. A native Qt dialog cannot offer folders and files
  in one step on Windows, because the native open dialog is either files-only or
  folders-only.

## [0.12.0] — 2026-11-29

One toolbar row instead of two.

### Changed

- **忽略 / 待同步 / 同步…** moved onto the row with 对比, so the window has a
  single control strip above the paths. The rule field takes the leftover width,
  which gives it more room than it had on its own row.
- A hairline separates the comparison settings from the ignore/sync group; without
  it the two clusters read as one long run of controls.

## [0.11.0] — 2026-11-29

The comparison controls moved to their own strip.

### Changed

- **对比 / 刷新 / 对比类型 / 只显示差异** now sit on a row directly under the menu
  bar, above the folder paths. They apply to the whole comparison rather than to
  one path field, and separating them stops the path edits from being squeezed
  when the window is narrow.
- The window starts with the cursor in the left path field instead of on the
  mode combo, whose focus ring was the loudest thing on screen at launch.

## [0.10.0] — 2026-11-29

An icon.

<img src="docs/appicon.png" width="96" alt="SuperCompare icon">

### Added

- **Application icon**: a yellow rounded square with "SC". The `.ico` is compiled
  into the executable through a Windows resource script, so Explorer, the
  taskbar and Alt-Tab show it; the PNG is embedded for Qt, which draws it in the
  title bar and in the About dialog.
- Multi-size icon (256 down to 16). Below 24 px the mark switches to a single
  "S", because two letters at 16 px are an unreadable smudge.
- `scripts/make-icon.py` regenerates the .ico and .png from code, so the icon is
  not an opaque binary someone has to guess how to edit.

## [0.9.1] — 2026-11-29

### Fixed

- **A console window no longer appears behind the app.** The UI target was
  configured with `WIN32_EXECUTABLE FALSE`, so MinGW linked a console-subsystem
  binary and Windows attached a black window on every launch. It is now a GUI
  subsystem binary; verified by reading the PE header (subsystem 2 instead of 3).
  The CLI stays a console tool, which is what scripts want.
- Trade-off worth knowing: a GUI-subsystem program has no console, so `qWarning`
  diagnostics no longer surface anywhere. Nothing in the shipping paths relies on
  them; they only existed for development.

## [0.9.0] — 2026-11-28

Compare two files directly, without wrapping them in folders first.

### Added

- **对比文件** on the start page: pick two files and their contents are compared
  straight away — CSV, XLSX and XLS land in the table view, text files in the
  line diff.
- **文件 › 对比文件…** in the comparison window (Ctrl+Shift+N) does the same, so
  a file pair can be opened without going back to the start page.
- The binding is registered in the shortcut table, so F1 lists it.

### Notes

- Dropping two files on the start page already did this; the button and the menu
  item make it discoverable instead of hidden behind a gesture.
- File pairs are still not written to the recent list: those entries reopen as
  folder comparisons.

## [0.8.0] — 2026-11-27

Legacy `.xls` workbooks.

### Added

- **`.xls` reader** (Excel 97-2003): parses the Compound File Binary container and
  the BIFF8 record stream directly, so the core keeps its promise of no Qt and no
  iconv dependency. Handles shared and inline strings, numbers, RK/MULRK
  encodings, booleans, errors, formulas (cached values), the 1904 date system and
  date formats from the XF/FORMAT tables.
- `.xls` files open in the table view and compare like any other spreadsheet,
  including key-column detection and cell-level highlighting.
- The CLI treats `.xls` as a spreadsheet too.
- `scripts/make-xls-fixtures.py` regenerates the two committed fixtures with
  `xlwt`, so the tests stay hermetic.

### Fixed

- **Date rendering was wrong from November onwards**: the calendar conversion
  used `+9` where the algorithm needs `-9`, so November and December rendered as
  months 11/12 only by coincidence and January came out as month 19. The
  original test only covered March. Regression tests now cover Nov, Dec and Jan.
- Trailing empty rows and columns left by writers that treat the DIMENSIONS
  record as a count (not a last index) are trimmed.

### Notes

- Excel 5.0/95 (BIFF5) files are rejected with a clear message asking for a
  re-save as `.xlsx`; their strings use a locale code page and supporting them
  properly needs a code-page table this reader deliberately avoids.

## [0.7.0] — 2026-11-26

Keyboard shortcuts, and the license texts reachable from inside the app.

### Added

- **Shortcuts**: F5 refresh, F6 swap, Alt+→ / Alt+← mark a sync direction,
  Alt+↓ jump to the next difference, Space toggle a mark, Ctrl+F focus the ignore
  rules, Ctrl+W close the window, Esc clear the status hint, Ctrl+N new
  comparison, F7 / Shift+F7 in the detail window.
- **快捷键 dialog (F1)** listing every binding, grouped by 文件 / 对比 / 同步 /
  详细窗口. The bindings are generated from one table, so the help cannot drift
  from the real keys.
- **关于 dialog**: version, copyright, license line and the build toolchain, with
  viewers for the Apache-2.0 text, the NOTICE and the third-party inventory.
  Both the main window (帮助 menu) and the start page (关于 button) open it.
- The legal texts are embedded in the executable as Qt resources, so the About
  dialog works even when the binary is copied somewhere without the files.

### Changed

- Sync marks move from Ctrl+→ / Ctrl+← to Alt+→ / Alt+←. Alt+arrow is the
  spelling the design document and file managers use; Ctrl+arrow is also what a
  text field wants for word navigation, so the old binding was always fighting
  the editors.

### Notes

- Space is scoped to the two trees: with focus in a path or rule field it types
  a space instead of marking.
- The 第三方声明 viewer shows NOTICE and THIRD_PARTY_NOTICES.md in one place,
  separated by file headings.

## [0.6.0] — 2026-11-23

Drag two folders (or two files) onto the start page to compare them.

### Added

- **Drop target on the start page**: dropping two folders opens a folder
  comparison; dropping two files opens the detail window directly, comparing
  their contents without a folder scan.
- **Drop feedback**: a 2 px accent border, tinted left/right halves and a
  `松开以对比` pill while a valid pair is over the window.
- **Two-step drops**: a single folder is remembered with `已选择 <name>，再拖入
  一个文件夹`, and the second drop completes the pair. The half of the window a
  folder was dropped on decides whether it becomes the left or the right side.
  Escape cancels a pending item.
- **Rejected drops explain themselves**: more than two items, a file mixed with
  a folder, or a path that no longer exists produce a status hint instead of
  doing nothing.
- File pairs are deliberately not written to the recent list, since those rows
  reopen through the folder-comparison path.

## [0.5.0] — 2026-11-16

The start page and remembered comparisons.

### Added

- **Start page window**: shows recent comparisons with the two paths and a
  relative timestamp, a `新建对比` button that asks for the two folders in
  sequence, and an empty state when there is nothing to show.
- **Recent sessions** persisted to `%LOCALAPPDATA%/SuperCompare/recent.json`: left and
  right roots, compare mode, ignore rules and last use. Upserted by path pair,
  newest first, capped at 20. Opened from the start page, a row restores its
  mode and rules before the first scan.
- **Missing paths** are dimmed with a `路径不存在` tooltip; opening one offers to
  remove the entry instead of failing.
- **Window lifetime** follows the design: the start page is the entry point, a
  comparison opens its own window, closing the last comparison returns to the
  start page, and only closing the start page with nothing else open quits.
- `文件` menu in the comparison window: `新建对比` (Ctrl+N) and `开始页面`.
- `--left/--right` still opens straight into a comparison and is recorded.

### Notes

- Session entries store the mode and ignore rules only; exported session files
  (`.scsession`) with column mapping and key column are still a later step.
- A malformed `recent.json` is ignored with a warning instead of being
  overwritten, so a hand-edited file can be fixed.

## [0.4.0] — 2026-11-16

Table comparison — CSV and Excel files are now compared cell by cell.

### Added

- **Table engine** (Qt-free): a `Sheet`/`Cell` model with typed cells (number,
  text, boolean, date, error) so comparison is type-aware instead of string-wise.
- **CSV/TSV reader**: delimiter sniffing (comma, semicolon, tab, pipe), RFC 4180
  quoting including embedded separators and newlines, number/boolean inference,
  UTF-8 BOM stripping and GB18030 decoding.
- **XLSX reader**: zip via miniz, SpreadsheetML via pugixml; shared strings
  (including rich-text runs), inline strings, booleans, errors, formulas, and
  date cells resolved through the style table.
- **Column mapping by header name** instead of position: a reordered column is
  reported as moved (with an arrow marker) rather than as a table full of
  changes. One-sided columns are structural and do not mark rows as changed.
- **Row alignment**: a key column is detected when one column is unique on the
  left and overlaps at least 80 % of the right, then joined by hash. Without a
  key, rows are anchored by unique content signatures and the gaps are paired
  positionally. `按位置` forces strict row-by-row comparison.
- **Cell comparison**: numeric tolerance, date serials, optional case and
  whitespace folding.
- **Table view** in the detail window: 文本/表格 switch, `主键列` selector that
  re-diffs in memory, summary line, reordered-column markers, cell-level
  highlighting.
- CLI compares two spreadsheets and reports row, cell and column statistics.

### Fixed

- A UTF-8 BOM no longer breaks the first header column of a CSV, which had made
  two identical Excel exports look like different schemas.

### Known limitations

- Shared-formula dependents do not resolve the master formula text; chartsheets
  appear as empty sheets.
- Without a key column the alignment is heuristic and the UI shows an
  approximate banner when few rows matched by content.

## [0.3.0] — 2026-11-16

The detail window. Double-click a file in either pane to see its text diff.

### Added

- **Text diff engine**: UTF-8 with BOM stripped, GB18030 converted when the bytes
  are not valid UTF-8, CRLF/LF/CR all treated as one line break, binary files
  detected. Line diff uses patience anchors with common prefix/suffix trimming.
- **Detail window**: two virtualised, custom-painted panes with line numbers,
  row tints by change kind and character-level highlighting of the differing
  part of a changed line.
- **Navigation**: F7 / Shift+F7 step through differences and wrap, with a
  `第 N / M 处差异` counter; vertical scrolling is synchronised between panes and
  can be switched off.
- **`--open <path>`**: opens the detail window for a path once the comparison
  finishes, which also makes the window scriptable.
- CLI: two file arguments run a text diff.

### Measured

- 200k lines: 80 ms. 2M lines / 82 MB: 0.89 s.
- 100k-line detail window: 138 ms to load and diff, 4 ms to first paint.

### Known limitation

- Files built from very few distinct lines (for example a 500k-line log cycling
  through 50 messages) are aligned coarsely; the diff is flagged `approximate`.

## [0.2.0] — 2026-11-15

Sync. The tool can now actually make two trees match.

### Added

- **Per-file sync direction**: mark an entry `→` (copy to the right), `←` (copy to
  the left), `✕←` (delete on the left) or `✕→` (delete on the right), from the
  context menu or with Ctrl+Right / Ctrl+Left. Marking a directory applies to
  every file under it.
- **Sync column** in the left pane showing the marks, and a `待同步 N 项` counter
  in the toolbar.
- **Preview dialog** before anything is written: counts of creates, overwrites
  and deletes, the full operation list with paths, and any marks that cannot
  become operations.
- **Execution** on a worker thread with the file copied through a temporary file
  and swapped in atomically; source timestamps are preserved so a follow-up scan
  does not report synced files as newer. Deletions go to the Recycle Bin.
- **Result dialog** listing created / overwritten / deleted / failed counts and
  the message for every failure; the comparison re-runs automatically.
- **Ignore rules**: a `忽略` field in the toolbar accepting `;`-separated globs
  (`*.tmp`, `build/`, `src/**/gen.c`), applied to the current comparison.
- **CLI sync**: `--sync-to right|left [--delete-orphans] [--yes]`. It prints the
  plan and does nothing unless `--yes` is given.

### Fixed

- Directory rule matching (`build/`) only worked at the root; it now matches at
  any depth, and pruning happens during enumeration.

### Notes

- Session persistence and the start page are not in this version yet.
- Sync works on files; empty directories left behind by a delete are not removed.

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
