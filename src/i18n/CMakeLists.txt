# Language packs: parsing, discovery and lookup for the interface strings.
# Qt Core only — the engine stays Qt-free, and the launcher needs this before the
# interface module is even loaded (its "interface module missing" box).
find_package(Qt6 6.5 QUIET COMPONENTS Core)
if(NOT Qt6_FOUND)
  message(STATUS "Qt6 not found - skipping the language pack library")
  return()
endif()

add_library(supercompare_i18n STATIC
  src/language_pack.cpp
  src/language_resolve.cpp
  src/language_manager.cpp
  include/supercompare/i18n/language_pack.hpp
  include/supercompare/i18n/language_manager.hpp
)

add_library(SuperCompare::i18n ALIAS supercompare_i18n)

target_include_directories(supercompare_i18n
  PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include
  # language_resolve.hpp is library-internal; the unit tests include it directly
  # through this directory.
  PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src
          # kProjectName only: the user pack directory is named after the product.
          ${CMAKE_SOURCE_DIR}/src/core/include)

target_link_libraries(supercompare_i18n PUBLIC Qt6::Core)
target_compile_features(supercompare_i18n PUBLIC cxx_std_20)

# Q_OBJECT lives in language_manager.hpp, so this target needs moc. The project
# never uses .ui files.
set_target_properties(supercompare_i18n PROPERTIES AUTOMOC ON AUTOUIC OFF)

if(MSVC)
  target_compile_options(supercompare_i18n PRIVATE /utf-8)
endif()
