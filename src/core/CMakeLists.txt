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
  src/table/xls_reader.cpp
  src/table/xlsx_reader.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/../../third-party/pugixml/pugixml.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/../../third-party/miniz/miniz.c
)

# The project is C++-only. miniz ships as C but its amalgamated source is
# portable C++; compiling it as C++ avoids enabling a second language. The
# zlib-compatible API is not needed (only the zip reader is used), and
# compiling it out keeps the vendored source warning-clean under -Wall -Wextra.
set_source_files_properties(
  ${CMAKE_CURRENT_SOURCE_DIR}/../../third-party/miniz/miniz.c
  PROPERTIES LANGUAGE CXX
)

add_library(SuperCompare::core ALIAS supercompare_core)

target_include_directories(supercompare_core
  PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include
  PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../../third-party/pugixml
          ${CMAKE_CURRENT_SOURCE_DIR}/../../third-party/miniz
)

target_compile_definitions(supercompare_core PRIVATE
  MINIZ_NO_ZLIB_APIS
  MINIZ_NO_ZLIB_COMPATIBLE_NAMES
)

target_compile_features(supercompare_core PUBLIC cxx_std_20)

if(WIN32)
  # Recycle Bin support (SHFileOperationW).
  target_link_libraries(supercompare_core PUBLIC shell32)
endif()
