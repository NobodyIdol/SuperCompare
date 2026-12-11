# The updater belongs to the kernel and needs Qt only for JSON, HTTP and file
# helpers; the engine stays Qt-free.
find_package(Qt6 6.5 QUIET COMPONENTS Core)
if(NOT Qt6_FOUND)
  message(STATUS "Qt6 not found - skipping the updater library "
                 "(pass -DCMAKE_PREFIX_PATH=<qt kit> to build it)")
  return()
endif()

add_library(supercompare_updater STATIC
  src/version.cpp
  src/manifest.cpp
)

add_library(SuperCompare::updater ALIAS supercompare_updater)

target_include_directories(supercompare_updater PUBLIC
  ${CMAKE_CURRENT_SOURCE_DIR}/include)

target_link_libraries(supercompare_updater PUBLIC Qt6::Core)
target_compile_features(supercompare_updater PUBLIC cxx_std_20)
