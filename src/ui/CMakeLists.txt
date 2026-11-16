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
  src/theme.cpp
  src/theme.h
)

target_link_libraries(supercompare-ui PRIVATE Qt6::Widgets SuperCompare::core)

set_target_properties(supercompare-ui PROPERTIES WIN32_EXECUTABLE FALSE)

if(MSVC)
  target_compile_options(supercompare-ui PRIVATE /utf-8)
endif()
