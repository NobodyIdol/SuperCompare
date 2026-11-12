#include "supercompare/version.hpp"

namespace sc {
namespace {

std::string_view platform_name() {
#if defined(_WIN32)
  return "windows";
#elif defined(__APPLE__)
  return "macos";
#elif defined(__linux__)
  return "linux";
#else
  return "unknown";
#endif
}

std::string_view compiler_name() {
#if defined(_MSC_VER)
  return "msvc";
#elif defined(__clang__)
  return "clang";
#elif defined(__GNUC__)
  return "gcc";
#else
  return "unknown";
#endif
}

std::string compiler_version() {
#if defined(_MSC_VER)
  return std::to_string(_MSC_VER);
#elif defined(__clang__)
  return __clang_version__;
#elif defined(__GNUC__)
  return __VERSION__;
#else
  return "unknown";
#endif
}

}  // namespace

std::string version() {
  return std::to_string(kVersionMajor) + "." + std::to_string(kVersionMinor) + "." +
         std::to_string(kVersionPatch);
}

std::string version_string() { return std::string(kProjectName) + " " + version(); }

std::string build_info() {
  return std::string(compiler_name()) + " " + compiler_version() + " / " +
         std::string(platform_name());
}

}  // namespace sc
