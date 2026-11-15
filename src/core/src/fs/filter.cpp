#include "supercompare/fs/filter.hpp"

#include <algorithm>
#include <string_view>
#include <vector>

namespace sc::fs {
namespace {

bool match_segment(std::string_view pattern, std::string_view text) {
  std::size_t p = 0;
  std::size_t t = 0;
  std::size_t star_p = std::string_view::npos;
  std::size_t star_t = 0;

  while (t < text.size()) {
    if (p < pattern.size() && (pattern[p] == '?' || pattern[p] == text[t])) {
      ++p;
      ++t;
      continue;
    }
    if (p < pattern.size() && pattern[p] == '*') {
      star_p = p++;
      star_t = t;
      continue;
    }
    if (star_p != std::string_view::npos) {
      p = star_p + 1;
      t = ++star_t;
      continue;
    }
    return false;
  }

  while (p < pattern.size() && pattern[p] == '*') {
    ++p;
  }
  return p == pattern.size();
}

std::vector<std::string_view> split(std::string_view s) {
  std::vector<std::string_view> out;
  std::size_t begin = 0;
  while (begin <= s.size()) {
    const std::size_t slash = s.find('/', begin);
    if (slash == std::string_view::npos) {
      if (begin < s.size()) {
        out.push_back(s.substr(begin));
      }
      break;
    }
    if (slash > begin) {
      out.push_back(s.substr(begin, slash - begin));
    }
    begin = slash + 1;
  }
  return out;
}

bool match_components(const std::vector<std::string_view>& pattern, std::size_t pi,
                      const std::vector<std::string_view>& path, std::size_t si) {
  if (pi == pattern.size()) {
    return si == path.size();
  }
  if (pattern[pi] == "**") {
    for (std::size_t k = si; k <= path.size(); ++k) {
      if (match_components(pattern, pi + 1, path, k)) {
        return true;
      }
    }
    return false;
  }
  if (si == path.size()) {
    return false;
  }
  if (!match_segment(pattern[pi], path[si])) {
    return false;
  }
  return match_components(pattern, pi + 1, path, si + 1);
}

/// Directory rules match the directory itself and everything below it.
bool match_prefix(const std::vector<std::string_view>& pattern,
                  const std::vector<std::string_view>& path, std::size_t start) {
  if (path.size() - start < pattern.size()) {
    return false;
  }
  for (std::size_t i = 0; i < pattern.size(); ++i) {
    if (!match_segment(pattern[i], path[start + i])) {
      return false;
    }
  }
  return true;
}

}  // namespace

PathFilter PathFilter::compile(const PathRules& rules) {
  PathFilter filter;

  auto add = [](std::vector<Rule>& target, const std::string& raw) {
    if (raw.empty()) {
      return;
    }
    Rule rule;
    rule.pattern = raw;
    // Normalize separators so rules written with '\' still work.
    std::replace(rule.pattern.begin(), rule.pattern.end(), '\\', '/');
    if (!rule.pattern.empty() && rule.pattern.back() == '/') {
      rule.directoryOnly = true;
      rule.pattern.pop_back();
    }
    if (!rule.pattern.empty()) {
      target.push_back(std::move(rule));
    }
  };

  for (const auto& rule : rules.exclude) {
    add(filter.exclude_, rule);
  }
  for (const auto& rule : rules.include) {
    add(filter.include_, rule);
  }
  return filter;
}

bool PathFilter::matches(const Rule& rule, std::string_view path) {
  const bool anchored = rule.pattern.find('/') != std::string::npos;
  const auto pattern_parts = split(rule.pattern);

  if (rule.directoryOnly) {
    const auto path_parts = split(path);
    if (anchored) {
      return match_prefix(pattern_parts, path_parts, 0);
    }
    // A bare name rule such as "build/" applies to a directory at any depth.
    for (std::size_t start = 0; start < path_parts.size(); ++start) {
      if (match_prefix(pattern_parts, path_parts, start)) {
        return true;
      }
    }
    return false;
  }
  if (!anchored) {
    // A bare name rule such as "*.tmp" applies at any depth.
    const std::size_t slash = path.rfind('/');
    const std::string_view leaf = slash == std::string_view::npos ? path : path.substr(slash + 1);
    return match_segment(pattern_parts.front(), leaf);
  }
  return match_components(pattern_parts, 0, split(path), 0);
}

bool PathFilter::excluded(std::string_view path) const {
  for (const auto& rule : exclude_) {
    if (matches(rule, path)) {
      return true;
    }
  }
  return false;
}

bool PathFilter::included(std::string_view path) const {
  if (include_.empty()) {
    return true;
  }
  for (const auto& rule : include_) {
    if (matches(rule, path)) {
      return true;
    }
  }
  return false;
}

}  // namespace sc::fs
