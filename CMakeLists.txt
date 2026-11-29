cmake_minimum_required(VERSION 3.24)

project(SuperCompare
        VERSION 0.12.0
        DESCRIPTION "File and folder comparison tool with first-class CSV/Excel support"
        LANGUAGES CXX)

# The Windows executable icon lives in a .rc file, which needs the RC language.
if(WIN32)
  enable_language(RC)
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Single-config generators need a default; multi-config (VS) ignores this.
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE RelWithDebInfo CACHE STRING "Build type" FORCE)
endif()

option(SUPERCOMPARE_BUILD_TESTS "Build the unit tests" ON)
option(SUPERCOMPARE_BUILD_UI "Build the Qt desktop application" ON)
option(SUPERCOMPARE_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" OFF)

if(MSVC)
  add_compile_options(/W4 /permissive- /utf-8 /Zc:__cplusplus /EHsc)
else()
  add_compile_options(-Wall -Wextra -Wpedantic -Wshadow -Wnon-virtual-dtor)
endif()

if(SUPERCOMPARE_WARNINGS_AS_ERRORS)
  if(MSVC)
    add_compile_options(/WX)
  else()
    add_compile_options(-Werror)
  endif()
endif()

# Make MinGW binaries self-contained: without this, every executable needs
# libstdc++-6.dll / libgcc_s_seh-1.dll / libwinpthread-1.dll on PATH.
if(MINGW)
  add_link_options(-static -static-libgcc -static-libstdc++)
endif()

add_subdirectory(src/core)
add_subdirectory(src/cli)

if(SUPERCOMPARE_BUILD_UI)
  add_subdirectory(src/ui)
endif()

if(SUPERCOMPARE_BUILD_TESTS)
  enable_testing()
  add_subdirectory(tests)
endif()
