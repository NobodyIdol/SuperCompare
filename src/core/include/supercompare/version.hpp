#pragma once

#include <string>
#include <string_view>

namespace sc {

inline constexpr std::string_view kProjectName{"SuperCompare"};
inline constexpr int kVersionMajor{0};
inline constexpr int kVersionMinor{11};
inline constexpr int kVersionPatch{0};

/// Semantic version, e.g. "0.1.0".
[[nodiscard]] std::string version();

/// Product name plus version, e.g. "SuperCompare 0.1.0".
[[nodiscard]] std::string version_string();

/// Compiler and platform, shown by `--verbose` and used in bug reports.
[[nodiscard]] std::string build_info();

}  // namespace sc
