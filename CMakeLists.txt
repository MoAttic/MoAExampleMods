cmake_minimum_required(VERSION 3.25)
project(MoAExampleMods VERSION 1.0.0 LANGUAGES C)

set(CMAKE_C_STANDARD 23)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE RelWithDebInfo)
endif()
include(CTest)

option(MODINSTALLER_ITEMS "Make the weapons and the pickups of a pack" OFF)
option(MODINSTALLER_MAPS "Make the arenas of a pack with their music, sounds and overlays" OFF)
set(MODINSTALLER_VERSION "" CACHE STRING "The version that --version prints, the project version when empty")
if(MODINSTALLER_VERSION STREQUAL "")
    set(installer_version "${PROJECT_VERSION}")
else()
    set(installer_version "${MODINSTALLER_VERSION}")
endif()

# Shimmy at one pinned commit brings the payload reader and the windows of the wizard. FETCHCONTENT_SOURCE_DIR_SHIMMY names a local
# checkout for an offline build.
include(FetchContent)
include(cmake/shared_source.cmake)
# pinned_source(<name> <repository> <commit>): declares one pinned source. It is read from the folder that the environment variable
# FETCHCONTENT_BASE_DIR names, where all builds of a machine share it. Without the variable the build tree fetches its own copy.
macro(pinned_source name repository commit)
    string(TOUPPER "${name}" pinned_upper)
    if(NOT FETCHCONTENT_SOURCE_DIR_${pinned_upper})
        motech_shared_source(pinned_folder ${name} GIT_REPOSITORY "${repository}" GIT_TAG "${commit}")
        if(pinned_folder)
            set(FETCHCONTENT_SOURCE_DIR_${pinned_upper} "${pinned_folder}")
        endif()
    endif()
    FetchContent_Declare(${name} GIT_REPOSITORY "${repository}" GIT_TAG "${commit}" EXCLUDE_FROM_ALL)
endmacro()
set(MODINSTALLER_TESTS ${BUILD_TESTING})
set(BUILD_TESTING OFF)
set(SHIMMY_BUILD_GUI ON CACHE BOOL "The wizard needs a window" FORCE)
pinned_source(shimmy https://github.com/MoAttic/Shimmy.git 0a596486d041b5ca9093571e5755d9af0a86a738)
FetchContent_MakeAvailable(shimmy)
set(BUILD_TESTING ${MODINSTALLER_TESTS})

# The schemas, the catalogs and the overlays go into the program as one archive.
file(GLOB_RECURSE assets CONFIGURE_DEPENDS RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}" schemas/*.json catalogs/*.json overlays/*)
set(assets_zip "${CMAKE_CURRENT_BINARY_DIR}/assets.zip")
set(assets_c "${CMAKE_CURRENT_BINARY_DIR}/assets.c")
add_custom_command(
    OUTPUT "${assets_c}"
    COMMAND "${CMAKE_COMMAND}" -E tar cf "${assets_zip}" --format=zip "--mtime=1980-01-02 00:00:00 UTC" -- ${assets}
    COMMAND "${CMAKE_COMMAND}" "-DIN=${assets_zip}" "-DOUT=${assets_c}" -DSYMBOL=installer_assets
            -P "${shimmy_SOURCE_DIR}/cmake/ShimmyEmbedFile.cmake"
    DEPENDS ${assets}
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
    COMMENT "Embedding the schemas, the catalogs and the overlays"
    VERBATIM)

file(GLOB core_sources CONFIGURE_DEPENDS src/core/*.c src/core/levels/*.c src/core/sounds/*.c src/core/shapes/*.c src/core/figures/*.c src/disc/*.c src/ps2/*.c)
file(GLOB_RECURSE game_sources CONFIGURE_DEPENDS src/games/*.c)
add_library(modinstaller_core STATIC ${core_sources} ${game_sources} src/install/browse.c src/install/install.c src/install/line.c
    src/install/places.c src/install/roms.c src/install/view.c src/install/wizard.c src/install/work.c "${assets_c}")
target_include_directories(modinstaller_core PUBLIC src)
target_compile_definitions(modinstaller_core PUBLIC _GNU_SOURCE MODINSTALLER_ITEMS=$<BOOL:${MODINSTALLER_ITEMS}>
    MODINSTALLER_MAPS=$<BOOL:${MODINSTALLER_MAPS}>)
set(THREADS_PREFER_PTHREAD_FLAG ON)
find_package(Threads REQUIRED)
target_link_libraries(modinstaller_core PUBLIC shimmy Threads::Threads)
if(UNIX)
    target_link_libraries(modinstaller_core PUBLIC m)
endif()

# One pack has the same bytes on every machine: no multiply and add in one step, and no square root in place of a power.
function(modinstaller_options target)
    target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic -Werror -Wshadow -Wvla -Wstrict-prototypes
        -Wmissing-prototypes -Wwrite-strings -Wimplicit-fallthrough -ffp-contract=off -fno-builtin-pow)
endfunction()
modinstaller_options(modinstaller_core)

if(WIN32)
    set(window_source src/install/window_windows.c)
else()
    set(window_source src/install/window_linux.c)
endif()
add_executable(modinstaller src/install/main.c ${window_source})
target_link_libraries(modinstaller PRIVATE modinstaller_core)
shimmy_add_win32_manifest_and_icon(TARGET modinstaller TITLE "MoAExampleMods" VERSION "${installer_version}")
target_compile_definitions(modinstaller PRIVATE INSTALLER_VERSION="${installer_version}")
modinstaller_options(modinstaller)

# Refuses game content in this repository.
add_executable(clean_gate tools/clean_gate.c tools/clean_gate_main.c)
target_link_libraries(clean_gate PRIVATE modinstaller_core)
modinstaller_options(clean_gate)

# The port witness of cakeunbake parity.
add_executable(packfacts parity/main.c parity/facts.c)
target_link_libraries(packfacts PRIVATE modinstaller_core)
modinstaller_options(packfacts)

# The bakes of the author. The navmesh bake alone needs C++, for Recast.
add_executable(groundpack bake/ground.c)
target_link_libraries(groundpack PRIVATE modinstaller_core)
modinstaller_options(groundpack)
option(MODINSTALLER_BAKE "Build the navmesh bake" OFF)
if(MODINSTALLER_BAKE)
    enable_language(CXX)
    set(CMAKE_CXX_STANDARD 17)
    set(RECASTNAVIGATION_DEMO OFF CACHE BOOL "" FORCE)
    set(RECASTNAVIGATION_TESTS OFF CACHE BOOL "" FORCE)
    set(RECASTNAVIGATION_EXAMPLES OFF CACHE BOOL "" FORCE)
    file(STRINGS bake/recast.h recast_line REGEX "define RECAST_COMMIT")
    string(REGEX REPLACE ".*\"([0-9a-f]+)\".*" "\\1" recast_commit "${recast_line}")
    set(BUILD_TESTING OFF)
    pinned_source(recast https://github.com/recastnavigation/recastnavigation.git ${recast_commit})
    FetchContent_MakeAvailable(recast)
    set(BUILD_TESTING ${MODINSTALLER_TESTS})
    add_library(recast_tile STATIC bake/recast.cpp)
    target_link_libraries(recast_tile PRIVATE Recast Detour)
    add_executable(navbake bake/main.c bake/links.c bake/falls.c)
    target_link_libraries(navbake PRIVATE modinstaller_core recast_tile)
    modinstaller_options(navbake)
endif()

if(BUILD_TESTING)
    file(GLOB test_sources CONFIGURE_DEPENDS tests/*.c tests/levels/*.c tests/sounds/*.c tests/shapes/*.c tests/figures/*.c)
    add_executable(modinstaller_tests ${test_sources} parity/facts.c tools/clean_gate.c bake/falls.c bake/links.c)
    target_include_directories(modinstaller_tests PRIVATE tests tools bake parity)
    target_link_libraries(modinstaller_tests PRIVATE modinstaller_core)
    modinstaller_options(modinstaller_tests)
    # GCC warns in the tests about locals around the setjmp of a refusal and reads a pushed triangle as too small.
    if(CMAKE_C_COMPILER_ID STREQUAL "GNU")
        target_compile_options(modinstaller_tests PRIVATE -Wno-clobbered -Wno-stringop-overread)
    endif()
    add_test(NAME unit COMMAND modinstaller_tests)
    if(MODINSTALLER_BAKE)
        add_executable(recast_tests tests/bake/test_recast.c)
        target_include_directories(recast_tests PRIVATE tests bake)
        target_link_libraries(recast_tests PRIVATE modinstaller_core recast_tile)
        modinstaller_options(recast_tests)
        add_test(NAME recast COMMAND recast_tests)
    endif()
    add_test(NAME clean_gate COMMAND clean_gate "${CMAKE_CURRENT_SOURCE_DIR}")
endif()
