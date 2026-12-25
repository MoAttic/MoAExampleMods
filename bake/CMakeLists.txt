cmake_minimum_required(VERSION 3.24)
project(navbake CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_BUILD_TYPE Release)

# The commit of Recast that every bake names. RECAST_COMMIT in navmesh.py holds the same one.
include(FetchContent)
set(RECASTNAVIGATION_DEMO OFF CACHE BOOL "" FORCE)
set(RECASTNAVIGATION_TESTS OFF CACHE BOOL "" FORCE)
set(RECASTNAVIGATION_EXAMPLES OFF CACHE BOOL "" FORCE)
FetchContent_Declare(recast
  GIT_REPOSITORY https://github.com/recastnavigation/recastnavigation.git
  GIT_TAG 6dc1667f580357e8a2154c28b7867bea7e8ad3a7)
FetchContent_MakeAvailable(recast)

add_executable(navbake navbake.cpp)
target_link_libraries(navbake Recast Detour)
# Static, so the program that a rented machine builds runs at home.
target_link_options(navbake PRIVATE -static)
