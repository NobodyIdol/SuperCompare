#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

#include "supercompare/fs/scanner.hpp"
#include "supercompare/fs/sync.hpp"
#include "supercompare/table/diff.hpp"
#include "supercompare/table/types.hpp"
#include "supercompare/text/diff.hpp"
#include "supercompare/text/document.hpp"
#include "supercompare/version.hpp"

namespace {

struct Options {
  std::string left;
  std::string right;
  std::string mode{"fast"};
  std::vector<std::string> exclude;
  bool list{false};
  bool exitCode{false};
  bool verbose{false};
  bool help{false};
  bool version{false};
  std::string syncTo;   // "right" | "left" | empty
  bool dryRun{true};
  bool yes{false};
  bool deleteOrphans{false};
  bool forceText{false};
};

void print_usage() {
  std::puts(
      "SuperCompare - file and folder comparison\n"
      "\n"
      "Usage:\n"
      "  supercompare --left <dir> --right <dir> [options]\n"
      "  supercompare --version | --help\n"
      "\n"
      "Options:\n"
      "  --mode fast|time|content   comparison strategy (default: fast)\n"
      "  --exclude <glob>           skip matching paths; repeatable\n"
      "  --list                     print every difference\n"
      "  --exit-code                exit 1 when differences are found\n"
      "  --sync-to right|left       make the other side match this one for every\n"
      "                             difference; prints the plan unless --yes is given\n"
      "  --yes                      actually perform the sync (destructive)\n"
      "  --delete-orphans           also delete files that exist only on the target\n"
      "  --verbose                  print compiler/build information\n");
}

const char* status_label(sc::fs::EntryStatus status) {
  using sc::fs::EntryStatus;
  switch (status) {
    case EntryStatus::Same:
      return "SAME   ";
    case EntryStatus::Different:
      return "DIFFER ";
    case EntryStatus::Newer:
      return "NEWER  ";
    case EntryStatus::Older:
      return "OLDER  ";
    case EntryStatus::LeftOnly:
      return "LEFT   ";
    case EntryStatus::RightOnly:
      return "RIGHT  ";
    case EntryStatus::Error:
      return "ERROR  ";
    default:
      return "FILTER ";
  }
}

sc::fs::CompareMode parse_mode(const std::string& value, bool& ok) {
  ok = true;
  if (value == "fast") {
    return sc::fs::CompareMode::Fast;
  }
  if (value == "time") {
    return sc::fs::CompareMode::TimeOnly;
  }
  if (value == "content") {
    return sc::fs::CompareMode::Content;
  }
  ok = false;
  return sc::fs::CompareMode::Fast;
}

bool parse(int argc, char** argv, Options& options) {
  for (int i = 1; i < argc; ++i) {
    const std::string_view arg{argv[i]};
    auto next = [&](std::string& out) {
      if (i + 1 >= argc) {
        return false;
      }
      out = argv[++i];
      return true;
    };

    if (arg == "--left") {
      if (!next(options.left)) {
        return false;
      }
    } else if (arg == "--right") {
      if (!next(options.right)) {
        return false;
      }
    } else if (arg == "--mode") {
      if (!next(options.mode)) {
        return false;
      }
    } else if (arg == "--exclude") {
      std::string pattern;
      if (!next(pattern)) {
        return false;
      }
      options.exclude.push_back(std::move(pattern));
    } else if (arg == "--list") {
      options.list = true;
    } else if (arg == "--exit-code") {
      options.exitCode = true;
    } else if (arg == "--sync-to") {
      if (!next(options.syncTo)) {
        return false;
      }
    } else if (arg == "--yes") {
      options.yes = true;
    } else if (arg == "--delete-orphans") {
      options.deleteOrphans = true;
    } else if (arg == "--text") {
      options.forceText = true;
    } else if (arg == "--verbose") {
      options.verbose = true;
    } else if (arg == "--version") {
      options.version = true;
    } else if (arg == "--help" || arg == "-h") {
      options.help = true;
    } else {
      std::printf("unknown option: %s\n", argv[i]);
      return false;
    }
  }
  return true;
}

void walk(const sc::fs::ScanResult& result, std::uint32_t index, const std::string& prefix,
          bool list, int& differences) {
  const sc::fs::Entry& entry = result.at(index);
  const std::string name(result.name_of(entry));
  const std::string full = prefix.empty() ? name : prefix + "/" + name;

  if (index != result.root()) {
    if (entry.status != sc::fs::EntryStatus::Same) {
      ++differences;
      if (list) {
        std::printf("  %s %s\n", status_label(entry.status), full.c_str());
      }
    }
  }

  for (std::size_t i = 0; i < result.children_count(entry); ++i) {
    walk(result, result.children_begin(entry)[i], full, list, differences);
  }
}

struct SilentSink : sc::fs::IProgressSink {};
struct SilentSyncProgress : sc::fs::ISyncProgress {};

}  // namespace

int main(int argc, char** argv) {
  Options options;
  if (!parse(argc, argv, options)) {
    print_usage();
    return 2;
  }
  if (options.help) {
    print_usage();
    return 0;
  }
  if (options.version) {
    std::printf("%s\n", sc::version_string().c_str());
    if (options.verbose) {
      std::printf("%s\n", sc::build_info().c_str());
    }
    return 0;
  }
  if (options.left.empty() || options.right.empty()) {
    print_usage();
    return 2;
  }

  bool mode_ok = true;
  const sc::fs::CompareMode mode = parse_mode(options.mode, mode_ok);
  if (!mode_ok) {
    std::printf("unknown mode: %s\n", options.mode.c_str());
    return 2;
  }

  sc::fs::ScanOptions scan;
  scan.mode = mode;
  scan.rules.exclude = options.exclude;

  SilentSink sink;
  try {
    const std::filesystem::path left_path(options.left);
    const std::filesystem::path right_path(options.right);

    // Two files: table diff for spreadsheets, text diff otherwise.
    std::error_code kind_ec;
    if (std::filesystem::is_regular_file(left_path, kind_ec) &&
        std::filesystem::is_regular_file(right_path, kind_ec)) {
      std::string extension = left_path.extension().string();
      std::transform(extension.begin(), extension.end(), extension.begin(),
                     [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
      const bool tabular = extension == ".csv" || extension == ".tsv" ||
                           extension == ".xlsx" || extension == ".xlsm" || extension == ".xls";

      if (tabular && !options.forceText) {
        const auto table_begin = std::chrono::steady_clock::now();
        const sc::table::Workbook left_book = sc::table::load_table(options.left);
        const sc::table::Workbook right_book = sc::table::load_table(options.right);
        if (left_book.sheets.empty() || right_book.sheets.empty()) {
          std::printf("no sheets to compare\n");
          return 2;
        }
        const sc::table::TableDiff table_diff =
            sc::table::diff_tables(left_book.sheets.front(), right_book.sheets.front(),
                                   sc::table::TableOptions{});
        const double table_ms = std::chrono::duration<double, std::milli>(
                                    std::chrono::steady_clock::now() - table_begin)
                                    .count();

        std::printf("rows %zu vs %zu | added %u | removed %u | changed %u | cells %u\n",
                    left_book.sheets.front().rowCount(), right_book.sheets.front().rowCount(),
                    table_diff.summary.rowsAdded, table_diff.summary.rowsRemoved,
                    table_diff.summary.rowsChanged, table_diff.summary.cellsChanged);
        std::printf("columns matched %u | moved %u | left-only %u | right-only %u | key %d\n",
                    table_diff.summary.columnsMatched, table_diff.summary.columnsMoved,
                    table_diff.summary.columnsLeftOnly, table_diff.summary.columnsRightOnly,
                    table_diff.keyColumn);
        std::printf("compared in %.0f ms%s\n", table_ms,
                    table_diff.approximate ? " (approximate)" : "");

        if (options.exitCode) {
          const bool same = table_diff.summary.rowsAdded == 0 &&
                            table_diff.summary.rowsRemoved == 0 &&
                            table_diff.summary.rowsChanged == 0 &&
                            table_diff.summary.columnsLeftOnly == 0 &&
                            table_diff.summary.columnsRightOnly == 0;
          return same ? 0 : 1;
        }
        return 0;
      }

      const auto begin = std::chrono::steady_clock::now();
      const sc::text::TextDocument left_doc = sc::text::TextDocument::load(left_path);
      const sc::text::TextDocument right_doc = sc::text::TextDocument::load(right_path);
      const sc::text::TextDiff text_diff = sc::text::diff(left_doc, right_doc);
      const double ms = std::chrono::duration<double, std::milli>(
                            std::chrono::steady_clock::now() - begin)
                            .count();

      std::printf("lines %zu vs %zu | changed %u | added %u | removed %u\n",
                  left_doc.line_count(), right_doc.line_count(), text_diff.changed,
                  text_diff.added, text_diff.removed);
      std::printf("diffed in %.0f ms%s\n", ms, text_diff.approximate ? " (approximate)" : "");

      if (options.list) {
        for (const auto& row : text_diff.rows) {
          if (row.kind == sc::text::RowKind::Same) {
            continue;
          }
          std::printf("  %s L%u R%u\n",
                      row.kind == sc::text::RowKind::Changed   ? "CHANGED"
                      : row.kind == sc::text::RowKind::LeftOnly ? "REMOVED"
                                                                : "ADDED",
                      row.left == sc::text::kNoLine ? 0u : row.left + 1,
                      row.right == sc::text::kNoLine ? 0u : row.right + 1);
        }
      }

      if (options.exitCode) {
        return text_diff.difference_count() == 0 ? 0 : 1;
      }
      return 0;
    }

    const sc::fs::ScanResult result =
        sc::fs::compare(left_path, right_path, scan, sink);

    int differences = 0;
    walk(result, result.root(), std::string{}, options.list, differences);

    const sc::fs::Summary& summary = result.summary();
    std::printf("total %u | same %u | different %u | newer %u | older %u | left %u | right %u | error %u\n",
                summary.total, summary.same, summary.different, summary.newer, summary.older,
                summary.leftOnly, summary.rightOnly, summary.error);
    std::printf("scanned %u entries in %.2f s\n", summary.total, summary.elapsedMs / 1000.0);

    for (const auto& error : result.errors()) {
      std::printf("  ERROR %s (code %u)\n", error.path.c_str(), error.code);
    }

    if (!options.syncTo.empty()) {
      const bool toRight = options.syncTo == "right";
      if (!toRight && options.syncTo != "left") {
        std::printf("--sync-to expects 'right' or 'left'\n");
        return 2;
      }

      std::vector<sc::fs::SyncAction> marks(result.size(), sc::fs::SyncAction::None);
      for (std::size_t i = 1; i < result.size(); ++i) {
        const sc::fs::Entry& entry = result.at(i);
        if (entry.status == sc::fs::EntryStatus::Same || entry.kind == sc::fs::EntryKind::Directory) {
          continue;  // directories are created implicitly by the file copies
        }
        if (toRight && entry.hasL) {
          marks[i] = sc::fs::SyncAction::CopyToRight;
        } else if (!toRight && entry.hasR) {
          marks[i] = sc::fs::SyncAction::CopyToLeft;
        } else if (options.deleteOrphans) {
          marks[i] = toRight ? sc::fs::SyncAction::DeleteRight : sc::fs::SyncAction::DeleteLeft;
        }
      }

      const sc::fs::SyncPlan plan = sc::fs::plan_sync(result, marks);
      std::printf("sync plan: create %u, overwrite %u, delete %u\n", plan.created, plan.overwritten,
                  plan.deleted);
      for (const auto& op : plan.ops) {
        std::printf("  %s %s\n",
                    op.action == sc::fs::SyncAction::CopyToRight   ? "->"
                    : op.action == sc::fs::SyncAction::CopyToLeft  ? "<-"
                    : op.action == sc::fs::SyncAction::DeleteLeft  ? "x<"
                                                                   : "x>",
                    op.relPath.c_str());
      }
      for (const auto& issue : plan.issues) {
        std::printf("  SKIP %s (%s)\n", issue.relPath.c_str(), sc::fs::sync_issue_name(issue.code));
      }

      if (!options.yes) {
        std::puts("dry run - pass --yes to execute");
        return 0;
      }

      sc::fs::SyncOptions sync;
      sync.useRecycleBin = true;
      sync.preserveTimestamps = true;
      SilentSyncProgress syncProgress;
      const sc::fs::SyncReport report = sc::fs::execute_sync(
          std::filesystem::path(options.left), std::filesystem::path(options.right), plan.ops, sync,
          syncProgress);

      std::printf("synced: created %u, overwritten %u, deleted %u, failed %u\n", report.created,
                  report.overwritten, report.deleted, report.failed);
      for (const auto& failure : report.failures) {
        const char* name = sc::fs::sync_issue_name(failure.code);
        if (failure.detail.empty()) {
          std::printf("  FAILED %s: %s\n", failure.relPath.c_str(), name);
        } else {
          std::printf("  FAILED %s: %s (%s)\n", failure.relPath.c_str(), name,
                      failure.detail.c_str());
        }
      }
      return report.failed == 0 ? 0 : 1;
    }

    if (options.exitCode) {
      return differences == 0 ? 0 : 1;
    }
    return 0;
  } catch (const std::exception& ex) {
    std::printf("error: %s\n", ex.what());
    return 2;
  }
}
