add_library(supercompare_core STATIC
  src/version.cpp
)

add_library(SuperCompare::core ALIAS supercompare_core)

target_include_directories(supercompare_core
  PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_compile_features(supercompare_core PUBLIC cxx_std_20)
