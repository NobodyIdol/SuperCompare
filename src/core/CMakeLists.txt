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
  src/fs/sync.cpp
  src/text/document.cpp
  src/text/diff.cpp
  src/table/table_loader.cpp
  src/table/table_dispatch.cpp
  src/table/table_diff.cpp
)

add_library(SuperCompare::core ALIAS supercompare_core)

target_include_directories(supercompare_core
  PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_compile_features(supercompare_core PUBLIC cxx_std_20)

if(WIN32)
  # Recycle Bin support (SHFileOperationW).
  target_link_libraries(supercompare_core PUBLIC shell32)
endif()
