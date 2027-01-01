cmake_minimum_required(VERSION 3.25)
project(MoAExampleMods VERSION 1.0.0 LANGUAGES C)

# A host takes the target moa_example_mods with FetchContent or add_subdirectory and gets that library alone. The programs and the tests are
# built only when this repository is the top of the build.
set(CMAKE_C_STANDARD 23)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
if(PROJECT_IS_TOP_LEVEL)
    if(NOT CMAKE_BUILD_TYPE)
        set(CMAKE_BUILD_TYPE RelWithDebInfo)
    endif()
    include(CTest)
endif()

option(MODINSTALLER_ITEMS "Make the weapons and the pickups of a pack" OFF)
option(MODINSTALLER_MAPS "Make the arenas of a pack with their music, sounds and overlays" OFF)

# The schemas, the catalogs and the overlays go into the library as one archive, beside the digest of all that decides what a pack holds.
file(GLOB_RECURSE assets CONFIGURE_DEPENDS RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}" schemas/*.json catalogs/*.json overlays/*)
file(GLOB_RECURSE makers CONFIGURE_DEPENDS RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}" src/core/*.[ch] src/disc/*.[ch] src/ps2/*.[ch]
    src/games/*.[ch])
list(JOIN assets "\n" asset_lines)
list(JOIN makers "\n" maker_lines)
set(assets_zip "${CMAKE_CURRENT_BINARY_DIR}/assets.zip")
set(assets_c "${CMAKE_CURRENT_BINARY_DIR}/assets.c")
set(pack_inputs "${CMAKE_CURRENT_BINARY_DIR}/pack_inputs.txt")
file(CONFIGURE OUTPUT "${pack_inputs}" CONTENT "${maker_lines}\n${asset_lines}\n" @ONLY)
add_custom_command(
    OUTPUT "${assets_c}"
    COMMAND "${CMAKE_COMMAND}" -E tar cf "${assets_zip}" --format=zip "--mtime=1980-01-02 00:00:00 UTC" -- ${assets}
    COMMAND "${CMAKE_COMMAND}" "-DARCHIVE=${assets_zip}" "-DINPUTS=${pack_inputs}"
            "-DSWITCHES=items $<BOOL:${MODINSTALLER_ITEMS}> maps $<BOOL:${MODINSTALLER_MAPS}>" "-DOUT=${assets_c}"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed.cmake"
    DEPENDS ${assets} ${makers} "${pack_inputs}" cmake/embed.cmake
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
    COMMENT "Embedding the schemas, the catalogs and the overlays"
    VERBATIM)

set(THREADS_PREFER_PTHREAD_FLAG ON)
find_package(Threads REQUIRED)

# What the sources of this repository see and a host does not. symbols.h gives each external name the prefix of the library.
add_library(modinstaller_inside INTERFACE)
target_include_directories(modinstaller_inside INTERFACE src)
target_compile_definitions(modinstaller_inside INTERFACE _GNU_SOURCE MODINSTALLER_ITEMS=$<BOOL:${MODINSTALLER_ITEMS}>
    MODINSTALLER_MAPS=$<BOOL:${MODINSTALLER_MAPS}>)
target_compile_options(modinstaller_inside INTERFACE "SHELL:-include \"${CMAKE_CURRENT_SOURCE_DIR}/src/core/symbols.h\"")

# One pack has the same bytes on every machine: no multiply and add in one step, and no square root in place of a power.
function(modinstaller_options target)
    target_link_libraries(${target} PRIVATE modinstaller_inside)
    target_compile_options(${target} PRIVATE -ffp-contract=off -fno-builtin-pow)
    if(PROJECT_IS_TOP_LEVEL)
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic -Werror -Wshadow -Wvla -Wstrict-prototypes -Wmissing-prototypes
            -Wwrite-strings -Wimplicit-fallthrough)
    endif()
endfunction()

file(GLOB core_sources CONFIGURE_DEPENDS src/core/*.c src/core/levels/*.c src/core/sounds/*.c src/core/shapes/*.c src/core/figures/*.c
    src/disc/*.c src/ps2/*.c)
file(GLOB_RECURSE game_sources CONFIGURE_DEPENDS src/games/*.c)
add_library(moa_example_mods STATIC ${core_sources} ${game_sources} src/install/install.c src/install/ledger.c src/install/library.c
    src/install/seen.c "${assets_c}")
target_include_directories(moa_example_mods PUBLIC include)
target_link_libraries(moa_example_mods PRIVATE Threads::Threads $<$<BOOL:${UNIX}>:m>)
modinstaller_options(moa_example_mods)
if(NOT PROJECT_IS_TOP_LEVEL)
    return()
endif()

# modinstaller_program(<name> <source>...): a program of this repository, which sees the inside of the library.
function(modinstaller_program name)
    add_executable(${name} ${ARGN})
    target_link_libraries(${name} PRIVATE moa_example_mods Threads::Threads $<$<BOOL:${UNIX}>:m>)
    modinstaller_options(${name})
endfunction()

# What a host does at its start, from a terminal.
modinstaller_program(modinstaller src/install/main.c)
if(WIN32)
    return() # the programs of the author and the tests run on Linux
endif()
# Refuses game content in this repository.
modinstaller_program(clean_gate tools/clean_gate.c tools/clean_gate_main.c)
# Ends the build at an external name of the library that a host could have too.
modinstaller_program(name_gate tools/name_gate.c tools/name_gate_main.c)
add_custom_command(TARGET name_gate POST_BUILD COMMAND name_gate "${CMAKE_NM}" "$<TARGET_FILE:moa_example_mods>" VERBATIM)
# The port witness of cakeunbake parity.
modinstaller_program(packfacts parity/main.c parity/facts.c)
# Holds the pack of each edition against that of the reference image, with the images of the author.
modinstaller_program(editions parity/editions.c)
# The bakes of the author. The navmesh bake alone needs C++, for Recast.
modinstaller_program(groundpack bake/ground.c)
option(MODINSTALLER_BAKE "Build the navmesh bake" OFF)
if(MODINSTALLER_BAKE)
    enable_language(CXX)
    set(CMAKE_CXX_STANDARD 17)
    set(RECASTNAVIGATION_DEMO OFF CACHE BOOL "" FORCE)
    set(RECASTNAVIGATION_TESTS OFF CACHE BOOL "" FORCE)
    set(RECASTNAVIGATION_EXAMPLES OFF CACHE BOOL "" FORCE)
    file(STRINGS bake/recast.h recast_line REGEX "define RECAST_COMMIT")
    string(REGEX REPLACE ".*\"([0-9a-f]+)\".*" "\\1" recast_commit "${recast_line}")
    # Recast is read from the folder that the environment variable FETCHCONTENT_BASE_DIR names, where all builds of a machine share it.
    # Without the variable the build tree fetches its own copy.
    include(FetchContent)
    include(cmake/shared_source.cmake)
    set(recast_repository https://github.com/recastnavigation/recastnavigation.git)
    if(NOT FETCHCONTENT_SOURCE_DIR_RECAST)
        motech_shared_source(recast_folder recast GIT_REPOSITORY "${recast_repository}" GIT_TAG "${recast_commit}")
        if(recast_folder)
            set(FETCHCONTENT_SOURCE_DIR_RECAST "${recast_folder}")
        endif()
    endif()
    FetchContent_Declare(recast GIT_REPOSITORY "${recast_repository}" GIT_TAG "${recast_commit}" EXCLUDE_FROM_ALL)
    FetchContent_MakeAvailable(recast)
    add_library(recast_tile STATIC bake/recast.cpp)
    target_link_libraries(recast_tile PRIVATE Recast Detour)
    modinstaller_program(navbake bake/main.c bake/links.c bake/falls.c)
    target_link_libraries(navbake PRIVATE recast_tile)
endif()

if(BUILD_TESTING)
    file(GLOB test_sources CONFIGURE_DEPENDS tests/*.c tests/levels/*.c tests/sounds/*.c tests/shapes/*.c tests/figures/*.c)
    modinstaller_program(modinstaller_tests ${test_sources} parity/facts.c tools/clean_gate.c tools/name_gate.c bake/falls.c bake/links.c)
    target_include_directories(modinstaller_tests PRIVATE tests tools bake parity)
    # GCC warns in the tests about locals around the setjmp of a refusal and reads a pushed triangle as too small.
    if(CMAKE_C_COMPILER_ID STREQUAL "GNU")
        target_compile_options(modinstaller_tests PRIVATE -Wno-clobbered -Wno-stringop-overread)
    endif()
    add_test(NAME unit COMMAND modinstaller_tests)
    if(MODINSTALLER_BAKE)
        modinstaller_program(recast_tests tests/bake/test_recast.c)
        target_include_directories(recast_tests PRIVATE tests bake)
        target_link_libraries(recast_tests PRIVATE recast_tile)
        add_test(NAME recast COMMAND recast_tests)
    endif()
    set(MODINSTALLER_IMAGES "" CACHE PATH "A folder with images of the games, whose packs the test editions compares")
    if(MODINSTALLER_IMAGES)
        add_test(NAME editions COMMAND editions "${MODINSTALLER_IMAGES}")
    endif()
    add_test(NAME clean_gate COMMAND clean_gate "${CMAKE_CURRENT_SOURCE_DIR}")
    # A game of its own that takes the library as MonkeyWars does.
    add_test(NAME host COMMAND "${CMAKE_CTEST_COMMAND}" --build-and-test "${CMAKE_CURRENT_SOURCE_DIR}/tests/host"
        "${CMAKE_CURRENT_BINARY_DIR}/host" --build-generator "${CMAKE_GENERATOR}" --build-options "-DCMAKE_C_COMPILER=${CMAKE_C_COMPILER}"
        "-DCMAKE_BUILD_TYPE=${CMAKE_BUILD_TYPE}" --test-command "${CMAKE_CURRENT_BINARY_DIR}/host/host" "${CMAKE_CURRENT_BINARY_DIR}/host")
endif()
