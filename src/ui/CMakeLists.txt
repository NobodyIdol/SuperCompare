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
)

# Legal texts embedded under :/legal/ for the About dialog.
qt_add_resources(supercompare-ui "legal_resources"
  PREFIX "/legal"
  BASE "../../"
  FILES
    ../../LICENSE
    ../../NOTICE
    ../../THIRD_PARTY_NOTICES.md
)

# Application icon: the .ico goes into the executable's resources so Explorer and
# the taskbar show it, the PNG is what Qt draws in the window and title bar.
if(WIN32)
  target_sources(supercompare-ui PRIVATE app.rc)
endif()

qt_add_resources(supercompare-ui "app_resources"
  PREFIX "/app"
  BASE "resources"
  FILES
    resources/appicon.png
    resources/appicon.ico
)

# The style sheet ships twice on purpose: embedded here as the fallback, and
# copied next to the executable under ui-pack/ (below) so a ui-pack update can
# restyle the application without rebuilding it. Both come from the same file,
# so the two copies cannot drift apart.
qt_add_resources(supercompare-ui "ui_pack_resources"
  PREFIX "/ui-pack"
  BASE "../ui-pack"
  FILES
    ../ui-pack/theme/base.qss
)

# The development build mirrors the packaged layout: the executable finds the
# style sheet on disk and falls back to the embedded copy when it is missing.
add_custom_command(TARGET supercompare-ui POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy_if_different
          "${CMAKE_CURRENT_SOURCE_DIR}/../ui-pack/theme/base.qss"
          "$<TARGET_FILE_DIR:supercompare-ui>/ui-pack/theme/base.qss"
  COMMENT "Mirroring ui-pack/ next to the executable"
)

target_link_libraries(supercompare-ui PRIVATE Qt6::Widgets SuperCompare::core)

# A GUI subsystem binary: without this MinGW links a console application and
# Windows opens a black window behind the app. The CLI stays a console tool.
set_target_properties(supercompare-ui PROPERTIES WIN32_EXECUTABLE TRUE)

if(MSVC)
  target_compile_options(supercompare-ui PRIVATE /utf-8)
endif()
