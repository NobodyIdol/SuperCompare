# The updater belongs to the kernel and needs Qt only for JSON, HTTP and file
# helpers; the engine stays Qt-free.
find_package(Qt6 6.5 QUIET COMPONENTS Core Network)
if(NOT Qt6_FOUND)
  message(STATUS "Qt6 not found - skipping the updater library "
                 "(pass -DCMAKE_PREFIX_PATH=<qt kit> to build it)")
  return()
endif()

add_library(supercompare_updater STATIC
  src/version.cpp
  src/manifest.cpp
  src/install.cpp
  src/service.cpp
  src/signature.cpp
  ${CMAKE_SOURCE_DIR}/third-party/miniz/miniz.c
)

# miniz ships as C but its amalgamated source is portable C++; compiling it as
# C++ keeps the project single-language. Only the zip reader is used.
set_source_files_properties(
  ${CMAKE_SOURCE_DIR}/third-party/miniz/miniz.c
  PROPERTIES LANGUAGE CXX
)

target_compile_definitions(supercompare_updater PRIVATE
  MINIZ_NO_ZLIB_APIS
  MINIZ_NO_ZLIB_COMPATIBLE_NAMES
)

add_library(SuperCompare::updater ALIAS supercompare_updater)

target_include_directories(supercompare_updater
  PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include
         ${CMAKE_SOURCE_DIR}/src/kernel_api/include
  PRIVATE ${CMAKE_SOURCE_DIR}/third-party/miniz)

target_link_libraries(supercompare_updater PUBLIC Qt6::Core Qt6::Network)
target_compile_features(supercompare_updater PUBLIC cxx_std_20)

# The update signature is verified with Windows CNG, so the repository carries no
# cryptography of its own.
if(WIN32)
  target_link_libraries(supercompare_updater PRIVATE bcrypt)
endif()
