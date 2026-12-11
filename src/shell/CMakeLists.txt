# The launcher is the kernel: it owns the process, the QApplication and (from the
# next milestone) the update machinery. Everything the user sees lives in the
# interface module it loads, so this target must stay small and stable.
find_package(Qt6 6.5 QUIET COMPONENTS Widgets)
if(NOT Qt6_FOUND)
  message(STATUS "Qt6 not found - skipping the launcher "
                 "(pass -DCMAKE_PREFIX_PATH=<qt kit> to build it)")
  return()
endif()

qt_add_executable(supercompare
  src/main.cpp
)

target_include_directories(supercompare PRIVATE
  ${CMAKE_SOURCE_DIR}/src/kernel_api/include
  # version.hpp is header-only, so the launcher reports the version without
  # linking the engine — it deliberately does not depend on the core library.
  ${CMAKE_SOURCE_DIR}/src/core/include)

if(WIN32)
  # The executable icon is resolved at link time, so it is the one icon a ui-pack
  # cannot replace.
  target_sources(supercompare PRIVATE app.rc)
endif()

set_target_properties(supercompare PROPERTIES
  OUTPUT_NAME "SuperCompare"
  WIN32_EXECUTABLE TRUE)

target_link_libraries(supercompare PRIVATE Qt6::Widgets SuperCompare::updater SuperCompare::i18n)

# The launcher speaks before the interface module exists: "找不到界面模块" is the
# one message it draws itself, and it must already be in the user's language. The
# packs are embedded here for the same reason the module embeds them — the
# packaged copy under ui-pack/i18n wins when it exists.
qt_add_resources(supercompare "launcher_i18n_resources"
  PREFIX "/ui-pack/i18n"
  BASE "${CMAKE_SOURCE_DIR}/src/ui-pack/i18n"
  FILES
    ${CMAKE_SOURCE_DIR}/src/ui-pack/i18n/zh-Hans.json
    ${CMAKE_SOURCE_DIR}/src/ui-pack/i18n/zh-Hant.json
    ${CMAKE_SOURCE_DIR}/src/ui-pack/i18n/en.json
)

# Running from the build tree should find the module it just built: the launcher
# is copied next to the plugin and its ui-pack.
if(TARGET supercompare_ui)
  add_dependencies(supercompare supercompare_ui)
  add_custom_command(TARGET supercompare POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "$<TARGET_FILE:supercompare>"
            "$<TARGET_FILE_DIR:supercompare_ui>/SuperCompare.exe"
    COMMENT "Copying the launcher next to the interface module")
endif()

if(MSVC)
  target_compile_options(supercompare PRIVATE /utf-8)
endif()
