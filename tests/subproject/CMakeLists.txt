# FetchContent consumer smoke, built by CI against this checkout. The parent
# owns a `docs` target on purpose: graphlib must not claim generic target names
# when it is a subproject. Usable manually:
#   cmake -B build/subproject -S tests/subproject && cmake --build build/subproject
cmake_minimum_required(VERSION 3.24)
project(graphlib_subproject_smoke CXX)
add_custom_target(docs)
include(FetchContent)
FetchContent_Declare(graphlib SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../..")
FetchContent_MakeAvailable(graphlib)
add_executable(subproject_smoke ../package/main.cpp)
target_link_libraries(subproject_smoke PRIVATE graphlib::graphlib)
