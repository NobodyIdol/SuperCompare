// Copyright 2026 江忠毅 (Jiang Zhongyi)
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <optional>
#include <string>
#include <string_view>

namespace sc::updater {

/// A three-part version as it appears in the update feed.
///
/// Prereleases are not modelled: the feed only carries releases, and the beta
/// channel is a separate feed rather than a qualifier on the version.
struct Version {
  int major = 0;
  int minor = 0;
  int patch = 0;

  friend bool operator==(const Version&, const Version&) = default;
  friend auto operator<=>(const Version&, const Version&) = default;

  [[nodiscard]] std::string str() const;
};

/// Parses "1.2.3"; anything else (a qualifier, a short form, a negative number)
/// is rejected rather than guessed at.
[[nodiscard]] std::optional<Version> parseVersion(std::string_view text);

}  // namespace sc::updater
