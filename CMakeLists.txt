cmake_minimum_required(VERSION 3.24)

# The version lives in exactly one place: src/core/include/supercompare/version.hpp.
# CMake reads it here so project(VERSION), the C++ constants that --diagnose and
# the About box print, and the artifact names cannot drift apart.
foreach(_sc_part Major Minor Patch)
  string(TOUPPER "${_sc_part}" _sc_part_id)
  file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/src/core/include/supercompare/version.hpp"
       _sc_line REGEX "kVersion${_sc_part}")
  if(NOT _sc_line)
    message(FATAL_ERROR
      "Cannot read kVersion${_sc_part} from src/core/include/supercompare/version.hpp")
  endif()
  # The line is `inline constexpr int kVersionMajor{0};` — every character except
  # the number is noise, and stripping it avoids escaping braces in a regex.
  string(REGEX REPLACE "[^0-9]" "" _sc_number "${_sc_line}")
  set(SUPERCOMPARE_VERSION_${_sc_part_id} "${_sc_number}")
endforeach()

set(SUPERCOMPARE_VERSION
    "${SUPERCOMPARE_VERSION_MAJOR}.${SUPERCOMPARE_VERSION_MINOR}.${SUPERCOMPARE_VERSION_PATCH}")

project(SuperCompare
        VERSION ${SUPERCOMPARE_VERSION}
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
# The language packs are Qt Core only and belong to neither the engine nor the
# updater; both binaries link them so each can translate before the other exists.
add_subdirectory(src/i18n)
add_subdirectory(src/updater)

if(SUPERCOMPARE_BUILD_UI)
  add_subdirectory(src/ui)
  # The launcher needs the kernel contract only; it loads the interface module at
  # run time, which is what makes the interface replaceable.
  if(TARGET supercompare_ui)
    add_subdirectory(src/shell)
  endif()
endif()

if(SUPERCOMPARE_BUILD_TESTS)
  enable_testing()
  add_subdirectory(tests)
endif()
