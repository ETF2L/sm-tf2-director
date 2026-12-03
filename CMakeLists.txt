# Copyright 2026 ETF2L Contributors, Dave
#
# Host build of the director library, its BSP world, the tool tf2-director (lab/)
# and the tests.
#   cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release && cmake --build build
cmake_minimum_required(VERSION 3.20)
# The released macOS tool runs on every Apple Silicon Mac; the released
# Windows tool needs no Visual C++ Redistributable. Both are set before
# project() so that they apply to every target, libtfdemo's too.
set(CMAKE_OSX_DEPLOYMENT_TARGET 11.0 CACHE STRING "the oldest macOS the binaries run on")
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
project(sm_tf2_director LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
if(NOT CMAKE_BUILD_TYPE)
	set(CMAKE_BUILD_TYPE Release)
endif()
# -ffp-contract=off: no fused multiply-add, which rounds once where the
# plugin's SSE2 32-bit arithmetic rounds twice and so gives other floats.
# x87 math, the other way to other floats, is avoided by SSE math: the
# host's x86_64 build has it always, the extension's x86 build sets
# -msse2 -mfpmath=sse for every translation unit (extension/AMBuildScript).
# MSVC's /fp:precise contracts nothing without /fp:contract, and its x64
# build uses SSE math.
if(MSVC)
	add_compile_options(/W3 /fp:precise)
else()
	add_compile_options(-Wall -Wextra -ffp-contract=off)
endif()

add_library(yyjson STATIC vendor/yyjson/yyjson.c)
target_include_directories(yyjson PUBLIC vendor/yyjson)

# libtfdemo (tf-demo-parser-cpp) from its GitHub release's source tarball,
# downloaded into the build directory once and checked against its SHA-256,
# for the tool's timeline and bake: a static library.
set(TFDEMO_VERSION 1.3.0)
set(TFDEMO_SHA256 7ad0e94f385f79ec6966d0ed95b9b33fbb7daf9b7cd9fe9b44faf336134bf19e)
set(TFDEMO_NAME tf-demo-parser-cpp-${TFDEMO_VERSION})
set(TFDEMO_URL
    https://github.com/davenonymous/tf-demo-parser-cpp/releases/download/v${TFDEMO_VERSION}/${TFDEMO_NAME}.tar.gz)
set(TFDEMO_TARBALL ${CMAKE_CURRENT_BINARY_DIR}/vendor/${TFDEMO_NAME}.tar.gz)
if(EXISTS ${TFDEMO_TARBALL})
	file(SHA256 ${TFDEMO_TARBALL} TFDEMO_ACTUAL_SHA256)
endif()
if(NOT TFDEMO_ACTUAL_SHA256 STREQUAL TFDEMO_SHA256)
	file(DOWNLOAD ${TFDEMO_URL} ${TFDEMO_TARBALL} EXPECTED_HASH SHA256=${TFDEMO_SHA256} STATUS TFDEMO_STATUS)
	list(GET TFDEMO_STATUS 0 TFDEMO_STATUS_CODE)
	if(NOT TFDEMO_STATUS_CODE EQUAL 0)
		message(FATAL_ERROR "cannot download ${TFDEMO_URL}: ${TFDEMO_STATUS}")
	endif()
endif()
set(TFDEMO_SOURCE_DIR ${CMAKE_CURRENT_BINARY_DIR}/vendor/${TFDEMO_NAME})
if(NOT EXISTS ${TFDEMO_SOURCE_DIR}/CMakeLists.txt)
	file(ARCHIVE_EXTRACT INPUT ${TFDEMO_TARBALL} DESTINATION ${CMAKE_CURRENT_BINARY_DIR}/vendor)
endif()
set(TFDEMO_BUILD_C_API OFF CACHE BOOL "" FORCE)
set(TFDEMO_BUILD_TOOLS OFF CACHE BOOL "" FORCE)
set(TFDEMO_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(TFDEMO_INSTALL OFF CACHE BOOL "" FORCE)
add_subdirectory(${TFDEMO_SOURCE_DIR} ${CMAKE_CURRENT_BINARY_DIR}/tfdemo EXCLUDE_FROM_ALL)

file(GLOB DIRECTOR_SOURCES CONFIGURE_DEPENDS core/src/*.cpp)
add_library(director STATIC ${DIRECTOR_SOURCES})
target_include_directories(director PUBLIC core/include)
target_link_libraries(director PUBLIC yyjson)

file(GLOB BSP_SOURCES CONFIGURE_DEPENDS bsp/src/*.cpp)
if(BSP_SOURCES)
	add_library(director_bsp STATIC ${BSP_SOURCES})
	target_include_directories(director_bsp PUBLIC bsp/include)
	target_link_libraries(director_bsp PUBLIC director)
endif()

# The recorded matches of etf2l-director, which lies next to this
# repository's directory (projects/etf2l/ beside projects/extensions/): the
# suite's default golden matches and the tests' demos. Set at configure time
# for another checkout.
get_filename_component(DIRECTOR_DEMOS_DEFAULT ${CMAKE_CURRENT_SOURCE_DIR}/../../etf2l/etf2l-director/server/demos
                       ABSOLUTE)
set(DIRECTOR_DEMOS_DIRECTORY ${DIRECTOR_DEMOS_DEFAULT} CACHE PATH
    "etf2l-director's server/demos, whose demostf/ and e2e-director.dem the tests read")
set(DIRECTOR_GOLDEN_DIRECTORY ${DIRECTOR_DEMOS_DIRECTORY}/golden CACHE PATH
    "the golden matches tf2-director suite --causal replays by default")
set(DIRECTOR_GOLDEN_PLANNED_DIRECTORY ${DIRECTOR_DEMOS_DIRECTORY}/golden-planned CACHE PATH
    "the golden matches tf2-director suite replays by default")
# The game directory the tool uses when neither --game nor DIRECTOR_GAME
# names one; empty for none (the released tool).
set(DIRECTOR_GAME_DEFAULT "" CACHE PATH
    "the tf directory tf2-director reads maps and models from by default")
set(GOLDEN_DEFINITIONS DIRECTOR_GOLDEN_DIRECTORY="${DIRECTOR_GOLDEN_DIRECTORY}"
                       DIRECTOR_GOLDEN_PLANNED_DIRECTORY="${DIRECTOR_GOLDEN_PLANNED_DIRECTORY}")
set(LAB_DEFINITIONS ${GOLDEN_DEFINITIONS} DIRECTOR_GAME_DEFAULT="${DIRECTOR_GAME_DEFAULT}")

file(GLOB LAB_SOURCES CONFIGURE_DEPENDS lab/src/*.cpp)
if(LAB_SOURCES)
	add_executable(tf2-director ${LAB_SOURCES})
	target_include_directories(tf2-director PRIVATE lab/include)
	target_compile_definitions(tf2-director PRIVATE ${LAB_DEFINITIONS})
	target_link_libraries(tf2-director PRIVATE director director_bsp tfdemo::tfdemo)
endif()

# The unit tests are built on Linux only.
file(GLOB TEST_SOURCES CONFIGURE_DEPENDS tests/*.cpp)
if(TEST_SOURCES AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
	add_executable(director-tests ${TEST_SOURCES})
	target_link_libraries(director-tests PRIVATE director)
	target_compile_definitions(director-tests PRIVATE ${GOLDEN_DEFINITIONS}
	                           DIRECTOR_DEMOS_DIRECTORY="${DIRECTOR_DEMOS_DIRECTORY}")
	# The extension's LiveDirector, which needs nothing of SourceMod.
	target_sources(director-tests PRIVATE extension/src/live_director.cpp)
	target_include_directories(director-tests PRIVATE extension/src)
	if(TARGET director_bsp)
		target_link_libraries(director-tests PRIVATE director_bsp)
	endif()
	# The lab's library parts, without its main and its commands.
	set(LAB_LIBRARY_SOURCES ${LAB_SOURCES})
	list(FILTER LAB_LIBRARY_SOURCES EXCLUDE REGEX "/(main|command_[a-z_]+)\\.cpp$")
	if(LAB_LIBRARY_SOURCES AND TARGET director_bsp)
		target_sources(director-tests PRIVATE ${LAB_LIBRARY_SOURCES})
		target_include_directories(director-tests PRIVATE lab/include)
		target_compile_definitions(director-tests PRIVATE DIRECTOR_GAME_DEFAULT="${DIRECTOR_GAME_DEFAULT}")
		target_link_libraries(director-tests PRIVATE tfdemo::tfdemo)
	endif()
	enable_testing()
	add_test(NAME director-tests COMMAND director-tests)
endif()
