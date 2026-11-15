#include "supercompare/fs/path_compare.hpp"

#include <cctype>

namespace sc::fs {
namespace {

inline char fold(char c, bool ignore_case) {
  if (!ignore_case) {
    return c;
  }
  return static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
}

}  // namespace

int path_compare(std::string_view a, std::string_view b, bool ignore_case) {
  std::size_t i = 0;
  std::size_t j = 0;

  while (i < a.size() && j < b.size()) {
    const char ca = a[i];
    const char cb = b[j];

    if (ca == '/') {
      if (cb == '/') {
        ++i;
        ++j;
        continue;
      }
      return -1;  // a's segment ended while b's continues: a sorts first
    }
    if (cb == '/') {
      return 1;
    }

    const char fa = fold(ca, ignore_case);
    const char fb = fold(cb, ignore_case);
    if (fa != fb) {
      return fa < fb ? -1 : 1;
    }
    ++i;
    ++j;
  }

  if (i < a.size()) {
    return 1;
  }
  if (j < b.size()) {
    return -1;
  }
  return 0;
}

bool path_equal(std::string_view a, std::string_view b, bool ignore_case) {
  return path_compare(a, b, ignore_case) == 0;
}

}  // namespace sc::fs
