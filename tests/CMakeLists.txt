include(FetchContent)

# Catch2 is a development-only dependency: it never ships, so it needs no entry
# in THIRD_PARTY_NOTICES.md and does not go through vcpkg.
FetchContent_Declare(
  Catch2
  GIT_REPOSITORY https://github.com/catchorg/Catch2.git
  GIT_TAG        v3.7.1
  GIT_SHALLOW    TRUE
)
FetchContent_MakeAvailable(Catch2)

add_executable(supercompare_tests
  unit/version_test.cpp
  unit/path_compare_test.cpp
  unit/path_arena_test.cpp
  unit/filter_test.cpp
  unit/text_test.cpp
  unit/table_test.cpp
  integration/scan_test.cpp
  integration/sync_test.cpp
)

target_link_libraries(supercompare_tests
  PRIVATE SuperCompare::core Catch2::Catch2WithMain
)

# Fixtures live in the source tree; the test binary runs from the build tree.
target_compile_definitions(supercompare_tests PRIVATE
  SUPERCOMPARE_FIXTURES="${CMAKE_SOURCE_DIR}/tests/fixtures"
)

list(APPEND CMAKE_MODULE_PATH ${catch2_SOURCE_DIR}/extras)
include(Catch)
catch_discover_tests(supercompare_tests)

# The language pack parser is Qt Core only, so its tests are a third binary.
# It includes the library's internal header (language_resolve.hpp) directly: the
# discovery order and the fallback chain are exactly the parts worth testing, and
# they are not part of the installed surface.
if(TARGET supercompare_i18n)
  add_executable(supercompare_i18n_tests
    i18n/language_pack_test.cpp
    i18n/language_resolve_test.cpp
    i18n/packs_test.cpp
  )
  target_link_libraries(supercompare_i18n_tests
    PRIVATE SuperCompare::i18n Catch2::Catch2WithMain
  )
  target_include_directories(supercompare_i18n_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/src/i18n/src)
  # The shipped packs are data in the source tree; the test checks them directly.
  target_compile_definitions(supercompare_i18n_tests PRIVATE
    SUPERCOMPARE_I18N_DIR="${CMAKE_SOURCE_DIR}/src/ui-pack/i18n")
  catch_discover_tests(supercompare_i18n_tests)
endif()

# The updater needs Qt (JSON, later HTTP), so its tests are a second binary that
# only exists in a Qt build.
if(TARGET supercompare_updater)
  add_executable(supercompare_updater_tests
    updater/version_test.cpp
    updater/manifest_test.cpp
    updater/install_test.cpp
    updater/signature_test.cpp
  )
  target_link_libraries(supercompare_updater_tests
    PRIVATE SuperCompare::updater Catch2::Catch2WithMain
  )
  catch_discover_tests(supercompare_updater_tests)
endif()
