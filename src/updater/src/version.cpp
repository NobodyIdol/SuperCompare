// Copyright 2026 江忠毅 (Jiang Zhongyi)
// SPDX-License-Identifier: Apache-2.0

#include "supercompare/updater/version.hpp"

#include <charconv>

namespace sc::updater {
namespace {

bool parsePart(std::string_view text, int* out) {
  if (text.empty()) {
    return false;
  }
  int value = 0;
  const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
  if (error != std::errc() || end != text.data() + text.size() || value < 0) {
    return false;
  }
  *out = value;
  return true;
}

}  // namespace

std::string Version::str() const {
  return std::to_string(major) + "." + std::to_string(minor) + "." + std::to_string(patch);
}

std::optional<Version> parseVersion(std::string_view text) {
  const auto first = text.find('.');
  if (first == std::string_view::npos) {
    return std::nullopt;
  }
  const auto second = text.find('.', first + 1);
  if (second == std::string_view::npos) {
    return std::nullopt;
  }
  if (text.find('.', second + 1) != std::string_view::npos) {
    return std::nullopt;
  }

  Version version;
  if (!parsePart(text.substr(0, first), &version.major) ||
      !parsePart(text.substr(first + 1, second - first - 1), &version.minor) ||
      !parsePart(text.substr(second + 1), &version.patch)) {
    return std::nullopt;
  }
  return version;
}

}  // namespace sc::updater
