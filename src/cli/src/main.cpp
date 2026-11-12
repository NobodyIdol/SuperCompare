#include <cstdio>
#include <string_view>

#include "supercompare/version.hpp"

namespace {

void print_usage() {
  std::puts(
      "SuperCompare - file and folder comparison\n"
      "\n"
      "Usage:\n"
      "  supercompare [--version] [--verbose] [--help]\n"
      "\n"
      "Comparison modes land with M1; this build only reports version info.");
}

}  // namespace

int main(int argc, char** argv) {
  bool verbose = false;
  bool printed = false;

  for (int i = 1; i < argc; ++i) {
    const std::string_view arg{argv[i]};
    if (arg == "--version") {
      std::printf("%s\n", sc::version_string().c_str());
      printed = true;
    } else if (arg == "--verbose") {
      verbose = true;
    } else if (arg == "--help" || arg == "-h") {
      print_usage();
      return 0;
    } else {
      std::printf("unknown option: %s\n", argv[i]);
      return 2;
    }
  }

  if (!printed) {
    std::printf("%s\n", sc::version_string().c_str());
  }
  if (verbose) {
    std::printf("%s\n", sc::build_info().c_str());
  }
  return 0;
}
