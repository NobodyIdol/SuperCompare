# Qt is optional: the core, CLI and tests must build without it.
find_package(Qt6 6.5 QUIET COMPONENTS Widgets)
if(NOT Qt6_FOUND)
  message(STATUS "Qt6 not found - skipping the interface module "
                 "(pass -DCMAKE_PREFIX_PATH=<qt kit> to build it)")
  return()
endif()

qt_standard_project_setup()

# The interface is a Qt plugin, not an executable: the launcher loads it, so a
# newer module can replace it without a new launcher. It links the core
# statically, which keeps std::string and exceptions inside one binary instead of
# crossing a DLL boundary.
qt_add_library(supercompare_ui MODULE
  src/plugin.cpp
  src/AppController.cpp
  src/AppController.h
  src/MainWindow.cpp
  src/MainWindow.h
  src/HistoryPanel.cpp
  src/HistoryPanel.h
  src/FolderCompareModel.cpp
  src/FolderCompareModel.h
  src/DetailWindow.cpp
  src/DetailWindow.h
  src/DiffTextView.cpp
  src/DiffTextView.h
  src/TableView.cpp
  src/TableView.h
  src/SessionStore.cpp
  src/SessionStore.h
  src/StartPage.cpp
  src/StartPage.h
  src/PathPickerDialog.cpp
  src/PathPickerDialog.h
  src/AboutDialog.cpp
  src/AboutDialog.h
  src/ShortcutsDialog.cpp
  src/ShortcutsDialog.h
  src/theme.cpp
  src/theme.h
  src/language.cpp
  src/language.h
  src/pack.cpp
  src/pack.h
  src/update_ui.cpp
  src/update_ui.h
)

target_include_directories(supercompare_ui PRIVATE
  ${CMAKE_SOURCE_DIR}/src/kernel_api/include)

# The ui-pack ships twice on purpose: embedded here as the fallback, and mirrored
# next to the launcher (below) as the replaceable copy, so a pack update can
# change the look of the application without rebuilding it. Both copies come from
# the same files, so they cannot drift apart.
qt_add_resources(supercompare_ui "ui_pack_resources"
  PREFIX "/ui-pack"
  BASE "../ui-pack"
  FILES
    ../ui-pack/theme/base.qss
    ../ui-pack/icons/appicon.png
)

# The language packs follow the same rule as the theme: the packaged copy wins,
# the embedded copy is the fallback. They are the single source of truth for
# every translated string, so a pack update needs no rebuild.
qt_add_resources(supercompare_ui "ui_pack_i18n_resources"
  PREFIX "/ui-pack/i18n"
  BASE "../ui-pack/i18n"
  FILES
    ../ui-pack/i18n/zh-Hans.json
    ../ui-pack/i18n/zh-Hant.json
    ../ui-pack/i18n/en.json
)

# The legal texts stay at the repository root — they are the evidence the license
# asks for — but they are embedded under /ui-pack/legal/ so that every pack file
# resolves through the same rule: packaged copy first, embedded copy second.
qt_add_resources(supercompare_ui "ui_pack_legal_resources"
  PREFIX "/ui-pack/legal"
  BASE "../../"
  FILES
    ../../LICENSE
    ../../NOTICE
    ../../THIRD_PARTY_NOTICES.md
)

# The development build mirrors the packaged layout. It sits next to the launcher
# because src/shell copies the launcher here after building.
add_custom_command(TARGET supercompare_ui POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy_directory
          "${CMAKE_CURRENT_SOURCE_DIR}/../ui-pack"
          "$<TARGET_FILE_DIR:supercompare_ui>/ui-pack"
  COMMAND ${CMAKE_COMMAND} -E make_directory
          "$<TARGET_FILE_DIR:supercompare_ui>/ui-pack/legal"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different
          "${CMAKE_CURRENT_SOURCE_DIR}/../../LICENSE"
          "${CMAKE_CURRENT_SOURCE_DIR}/../../NOTICE"
          "${CMAKE_CURRENT_SOURCE_DIR}/../../THIRD_PARTY_NOTICES.md"
          "$<TARGET_FILE_DIR:supercompare_ui>/ui-pack/legal"
  COMMENT "Mirroring ui-pack/ next to the launcher"
)

target_link_libraries(supercompare_ui PRIVATE Qt6::Widgets SuperCompare::core SuperCompare::i18n)

# The project has no .ui files. Turning AUTOUIC off also keeps a future `ui_*.h`
# header from being mistaken for a generated form header.
set_target_properties(supercompare_ui PROPERTIES AUTOUIC OFF)

if(MSVC)
  target_compile_options(supercompare_ui PRIVATE /utf-8)
endif()
