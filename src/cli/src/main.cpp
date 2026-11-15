#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

#include "supercompare/fs/scanner.hpp"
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
    const sc::fs::ScanResult result =
        sc::fs::compare(std::filesystem::path(options.left), std::filesystem::path(options.right),
                        scan, sink);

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

    if (options.exitCode) {
      return differences == 0 ? 0 : 1;
    }
    return 0;
  } catch (const std::exception& ex) {
    std::printf("error: %s\n", ex.what());
    return 2;
  }
}
