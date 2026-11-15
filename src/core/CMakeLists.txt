add_library(supercompare_core STATIC
  src/version.cpp
  src/fs/path_arena.cpp
  src/fs/path_compare.cpp
  src/fs/filter.cpp
  src/fs/enumerate.cpp
  src/fs/merge.cpp
  src/fs/build_tree.cpp
  src/fs/scan_result.cpp
  src/fs/scanner.cpp
)

add_library(SuperCompare::core ALIAS supercompare_core)

target_include_directories(supercompare_core
  PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_compile_features(supercompare_core PUBLIC cxx_std_20)
