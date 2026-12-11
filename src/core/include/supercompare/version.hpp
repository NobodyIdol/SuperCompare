#pragma once

#include <string>
#include <string_view>

namespace sc {

inline constexpr std::string_view kProjectName{"SuperCompare"};
inline constexpr int kVersionMajor{0};
inline constexpr int kVersionMinor{21};
inline constexpr int kVersionPatch{1};

/// Semantic version, e.g. "0.18.0".
///
/// Header-only on purpose: the launcher, the interface module and the CLI all
/// report the same numbers without linking the core library.
[[nodiscard]] inline std::string version() {
  return std::to_string(kVersionMajor) + "." + std::to_string(kVersionMinor) + "." +
         std::to_string(kVersionPatch);
}

/// Product name plus version, e.g. "SuperCompare 0.18.0".
[[nodiscard]] inline std::string version_string() {
  return std::string(kProjectName) + " " + version();
}

/// Compiler and platform, shown by `--verbose` and used in bug reports.
[[nodiscard]] inline std::string build_info() {
#if defined(_MSC_VER)
  const std::string compiler = "msvc " + std::to_string(_MSC_VER);
#elif defined(__clang__)
  const std::string compiler = std::string("clang ") + __clang_version__;
#elif defined(__GNUC__)
  const std::string compiler = std::string("gcc ") + __VERSION__;
#else
  const std::string compiler = "unknown";
#endif

#if defined(_WIN32)
  const std::string platform = "windows";
#elif defined(__APPLE__)
  const std::string platform = "macos";
#elif defined(__linux__)
  const std::string platform = "linux";
#else
  const std::string platform = "unknown";
#endif

  return compiler + " / " + platform;
}

}  // namespace sc
