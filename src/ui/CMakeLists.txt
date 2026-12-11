# Qt is optional: the core, CLI and tests must build without it.
find_package(Qt6 6.5 QUIET COMPONENTS Widgets)
if(NOT Qt6_FOUND)
  message(STATUS "Qt6 not found - skipping the UI target "
                 "(pass -DCMAKE_PREFIX_PATH=<qt kit> to build it)")
  return()
endif()

qt_standard_project_setup()

qt_add_executable(supercompare-ui
  src/main.cpp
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
  src/pack.cpp
  src/pack.h
)

# The ui-pack ships twice on purpose: embedded here as the fallback, and mirrored
# next to the executable (below) as the replaceable copy, so a pack update can
# change the look of the application without rebuilding it. Both copies come from
# the same files, so they cannot drift apart.
qt_add_resources(supercompare-ui "ui_pack_resources"
  PREFIX "/ui-pack"
  BASE "../ui-pack"
  FILES
    ../ui-pack/theme/base.qss
    ../ui-pack/icons/appicon.png
)

# The legal texts stay at the repository root — they are the evidence the license
# asks for — but they are embedded under /ui-pack/legal/ so that every pack file
# resolves through the same rule: packaged copy first, embedded copy second.
qt_add_resources(supercompare-ui "ui_pack_legal_resources"
  PREFIX "/ui-pack/legal"
  BASE "../../"
  FILES
    ../../LICENSE
    ../../NOTICE
    ../../THIRD_PARTY_NOTICES.md
)

# Application icon: the .ico goes into the executable's resources so Explorer and
# the taskbar show it; that one cannot be replaced by a pack. The PNG is what Qt
# draws in the window and title bar, and it comes from the pack.
if(WIN32)
  target_sources(supercompare-ui PRIVATE app.rc)
endif()

# The development build mirrors the packaged layout: the executable finds the
# pack on disk and falls back to the embedded copy when it is missing.
add_custom_command(TARGET supercompare-ui POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy_directory
          "${CMAKE_CURRENT_SOURCE_DIR}/../ui-pack"
          "$<TARGET_FILE_DIR:supercompare-ui>/ui-pack"
  COMMAND ${CMAKE_COMMAND} -E make_directory
          "$<TARGET_FILE_DIR:supercompare-ui>/ui-pack/legal"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different
          "${CMAKE_CURRENT_SOURCE_DIR}/../../LICENSE"
          "${CMAKE_CURRENT_SOURCE_DIR}/../../NOTICE"
          "${CMAKE_CURRENT_SOURCE_DIR}/../../THIRD_PARTY_NOTICES.md"
          "$<TARGET_FILE_DIR:supercompare-ui>/ui-pack/legal"
  COMMENT "Mirroring ui-pack/ next to the executable"
)

target_link_libraries(supercompare-ui PRIVATE Qt6::Widgets SuperCompare::core)

# The project has no .ui files. Turning AUTOUIC off also keeps a future `ui_*.h`
# header from being mistaken for a generated form header.
set_target_properties(supercompare-ui PROPERTIES AUTOUIC OFF)

# A GUI subsystem binary: without this MinGW links a console application and
# Windows opens a black window behind the app. The CLI stays a console tool.
set_target_properties(supercompare-ui PROPERTIES WIN32_EXECUTABLE TRUE)

if(MSVC)
  target_compile_options(supercompare-ui PRIVATE /utf-8)
endif()
