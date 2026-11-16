#include "supercompare/text/diff.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstddef>
#include <unordered_map>
#include <utility>
#include <vector>

namespace sc::text {
namespace {

constexpr std::uint64_t kFnvOffset = 1469598103934665603ull;
constexpr std::uint64_t kFnvPrime = 1099511628211ull;

std::uint64_t hash_line(std::string_view text) {
  std::uint64_t hash = kFnvOffset;
  for (char c : text) {
    hash ^= static_cast<unsigned char>(c);
    hash *= kFnvPrime;
  }
  return hash;
}

struct Match {
  std::uint32_t a{0};
  std::uint32_t b{0};
};

/// Longest increasing subsequence over the b coordinates of already ordered
/// candidates. This is the step that turns "unique lines present on both sides"
/// into a monotonically increasing anchor set.
std::vector<Match> longest_increasing(std::vector<Match> candidates) {
  std::vector<Match> result;
  if (candidates.empty()) {
    return result;
  }

  std::vector<std::uint32_t> tails;
  std::vector<std::size_t> tail_owner;
  std::vector<std::size_t> previous(candidates.size(), static_cast<std::size_t>(-1));

  for (std::size_t i = 0; i < candidates.size(); ++i) {
    const auto it = std::lower_bound(tails.begin(), tails.end(), candidates[i].b);
    const std::size_t position = static_cast<std::size_t>(it - tails.begin());
    if (it == tails.end()) {
      tails.push_back(candidates[i].b);
      tail_owner.push_back(i);
    } else {
      *it = candidates[i].b;
      tail_owner[position] = i;
    }
    if (position > 0) {
      previous[i] = tail_owner[position - 1];
    }
  }

  for (std::size_t index = tail_owner.back(); index != static_cast<std::size_t>(-1);
       index = previous[index]) {
    result.push_back(candidates[index]);
  }
  std::reverse(result.begin(), result.end());
  return result;
}

/// Patience diff over one range pair. Anchors are lines that appear exactly
/// once in both ranges; everything between them recurses. Ranges with no such
/// line are left to the caller to pair up wholesale.
///
/// Anchor detection sorts (hash, side, index) tuples instead of filling two
/// hash maps: fewer allocations, better locality, and the common case where the
/// surviving lines are already in order skips the LIS entirely.
void patience_range(const std::vector<std::uint64_t>& left_hashes,
                    const std::vector<std::uint64_t>& right_hashes, std::uint32_t a0,
                    std::uint32_t a1, std::uint32_t b0, std::uint32_t b1,
                    std::vector<Match>& matches, bool& approximate) {
  struct Entry {
    std::uint64_t hash;
    std::uint32_t index;
    std::uint32_t side;  // 0 = left, 1 = right
  };

  std::vector<std::array<std::uint32_t, 4>> stack;
  stack.push_back({a0, a1, b0, b1});
  std::vector<Entry> entries;
  std::vector<Match> candidates;

  while (!stack.empty()) {
    const auto range = stack.back();
    stack.pop_back();
    std::uint32_t la = range[0];
    std::uint32_t lb = range[1];
    std::uint32_t ra = range[2];
    std::uint32_t rb = range[3];

    while (la < lb && ra < rb && left_hashes[la] == right_hashes[ra]) {
      matches.push_back({la, ra});
      ++la;
      ++ra;
    }
    while (lb > la && rb > ra && left_hashes[lb - 1] == right_hashes[rb - 1]) {
      --lb;
      --rb;
      matches.push_back({lb, rb});
    }
    if (la >= lb || ra >= rb) {
      continue;
    }

    entries.clear();
    entries.reserve(static_cast<std::size_t>(lb - la) + (rb - ra));
    for (std::uint32_t i = la; i < lb; ++i) {
      entries.push_back({left_hashes[i], i, 0});
    }
    for (std::uint32_t j = ra; j < rb; ++j) {
      entries.push_back({right_hashes[j], j, 1});
    }
    std::sort(entries.begin(), entries.end(), [](const Entry& x, const Entry& y) {
      if (x.hash != y.hash) {
        return x.hash < y.hash;
      }
      return x.side < y.side;
    });

    candidates.clear();
    for (std::size_t i = 0; i < entries.size();) {
      std::size_t j = i + 1;
      while (j < entries.size() && entries[j].hash == entries[i].hash) {
        ++j;
      }
      if (j - i == 2 && entries[i].side == 0 && entries[i + 1].side == 1) {
        candidates.push_back({entries[i].index, entries[i + 1].index});
      }
      i = j;
    }

    if (candidates.empty()) {
      // No line is unique in both ranges, so patience has nothing to anchor on.
      // Resynchronise greedily instead of reporting the whole block as changed:
      // walk both sides and, when the current lines differ, look a short way
      // ahead for a line that exists on the other side and jump to it.
      constexpr std::uint32_t kLookahead = 64;
      std::uint32_t i = la;
      std::uint32_t j = ra;
      while (i < lb && j < rb) {
        if (left_hashes[i] == right_hashes[j]) {
          matches.push_back({i, j});
          ++i;
          ++j;
          continue;
        }
        bool jumped = false;
        for (std::uint32_t k = 1; k <= kLookahead && !jumped; ++k) {
          if (i + k < lb && left_hashes[i + k] == right_hashes[j]) {
            i += k;
            jumped = true;
          } else if (j + k < rb && right_hashes[j + k] == left_hashes[i]) {
            j += k;
            jumped = true;
          }
        }
        if (!jumped) {
          ++i;
          ++j;
        }
      }
      if (lb - la > 1024 && rb - ra > 1024) {
        approximate = true;
      }
      continue;
    }

    std::sort(candidates.begin(), candidates.end(),
              [](const Match& x, const Match& y) { return x.a < y.a; });

    // The usual case: changes are sparse, so the surviving lines already appear
    // in the same order on both sides and the LIS is the whole candidate list.
    bool ordered = true;
    for (std::size_t i = 1; i < candidates.size(); ++i) {
      if (candidates[i].b <= candidates[i - 1].b) {
        ordered = false;
        break;
      }
    }
    const std::vector<Match> anchors =
        ordered ? candidates : longest_increasing(candidates);

    std::uint32_t pa = la;
    std::uint32_t pb = ra;
    for (const Match& anchor : anchors) {
      if (anchor.a > pa && anchor.b > pb) {
        stack.push_back({pa, anchor.a, pb, anchor.b});
      }
      matches.push_back(anchor);
      pa = anchor.a + 1;
      pb = anchor.b + 1;
    }
    if (lb > pa && rb > pb) {
      stack.push_back({pa, lb, pb, rb});
    }
  }
}

}  // namespace

TextDiff diff(const TextDocument& left, const TextDocument& right) {
  const std::uint32_t left_count = static_cast<std::uint32_t>(left.line_count());
  const std::uint32_t right_count = static_cast<std::uint32_t>(right.line_count());

  std::vector<std::uint64_t> left_hashes(left_count);
  std::vector<std::uint64_t> right_hashes(right_count);
  for (std::uint32_t i = 0; i < left_count; ++i) {
    left_hashes[i] = hash_line(left.line(i));
  }
  for (std::uint32_t i = 0; i < right_count; ++i) {
    right_hashes[i] = hash_line(right.line(i));
  }

  std::vector<Match> matches;
  bool approximate = false;
  patience_range(left_hashes, right_hashes, 0, left_count, 0, right_count, matches, approximate);

  std::sort(matches.begin(), matches.end(),
            [](const Match& x, const Match& y) { return x.a < y.a; });

  TextDiff result;
  result.approximate = approximate;

  std::uint32_t ai = 0;
  std::uint32_t bi = 0;

  auto emit_gap = [&](std::uint32_t a_end, std::uint32_t b_end) {
    const std::uint32_t paired = std::min(a_end - ai, b_end - bi);
    for (std::uint32_t k = 0; k < paired; ++k) {
      result.rows.push_back({ai + k, bi + k, RowKind::Changed});
      ++result.changed;
    }
    for (std::uint32_t k = paired; k < a_end - ai; ++k) {
      result.rows.push_back({ai + k, kNoLine, RowKind::LeftOnly});
      ++result.removed;
    }
    for (std::uint32_t k = paired; k < b_end - bi; ++k) {
      result.rows.push_back({kNoLine, bi + k, RowKind::RightOnly});
      ++result.added;
    }
  };

  for (const Match& match : matches) {
    emit_gap(match.a, match.b);
    // The hashes agreed; confirm on the actual text so a collision cannot turn
    // two different lines into an "identical" row.
    if (left.line(match.a) == right.line(match.b)) {
      result.rows.push_back({match.a, match.b, RowKind::Same});
    } else {
      result.rows.push_back({match.a, match.b, RowKind::Changed});
      ++result.changed;
    }
    ai = match.a + 1;
    bi = match.b + 1;
  }
  emit_gap(left_count, right_count);

  return result;
}

LineWordDiff diff_words(std::string_view left, std::string_view right) {
  const std::size_t shorter = std::min(left.size(), right.size());
  std::size_t prefix = 0;
  while (prefix < shorter && left[prefix] == right[prefix]) {
    ++prefix;
  }

  std::size_t suffix = 0;
  while (suffix < shorter - prefix && left[left.size() - 1 - suffix] == right[right.size() - 1 - suffix]) {
    ++suffix;
  }

  auto build_spans = [](std::string_view text, std::size_t head, std::size_t tail) {
    std::vector<Span> spans;
    if (head > 0) {
      spans.push_back({0, static_cast<std::uint32_t>(head), false});
    }
    const std::size_t middle = text.size() - head - tail;
    if (middle > 0) {
      spans.push_back({static_cast<std::uint32_t>(head), static_cast<std::uint32_t>(middle), true});
    }
    if (tail > 0) {
      spans.push_back({static_cast<std::uint32_t>(text.size() - tail), static_cast<std::uint32_t>(tail),
                       false});
    }
    return spans;
  };

  LineWordDiff result;
  if (left == right) {
    return result;
  }
  result.left = build_spans(left, prefix, suffix);
  result.right = build_spans(right, prefix, suffix);
  return result;
}

}  // namespace sc::text
