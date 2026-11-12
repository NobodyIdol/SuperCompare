add_executable(supercompare-cli src/main.cpp)
target_link_libraries(supercompare-cli PRIVATE SuperCompare::core)
