cmake_minimum_required(VERSION 3.20...3.31)
project(q4b)
set(PROJECT_GUI_NAME ${PROJECT_NAME}-gui)
set(PROJECT_TESTS_NAME ${PROJECT_NAME}-tests)
set(PROJECT_LIB_NAME ${PROJECT_NAME}-lib)

# Note: when changing these defaults, you have to delete CMakeCache.txt
option(Q4B_ENABLE_LZ4    "Enable LZ4 compression and decompression" ON)
option(Q4B_ENABLE_ZSTD   "Enable Zstandard compression and decompression" ON)
option(Q4B_ENABLE_BROTLI "Enable Brotli compression and decompression" ON)
option(Q4B_ENABLE_SNAPPY "Enable Snappy compression and decompression" ON)
option(Q4B_ENABLE_ZLIB   "Enable zlib compression and decompression" ON)
option(Q4B_ENABLE_LZMA   "Enable LZMA compression and decompression" ON)
option(Q4B_ENABLE_STB    "Enable stb_compress compression and decompression" ON)
set(Q4B_SCHEME_LIBS)

option(Q4B_BUILD_TESTS    "Build tests" ON)
option(Q4B_ADVANCED_TESTS "Enable advanced tests" OFF) # Currently only adds testing zstd --max
option(Q4B_BUILD_GUI      "Build the GUI" ON)

set(CMAKE_CXX_STANDARD 23) # C++23 requires CMake 3.20
set(CMAKE_CXX_STANDARD_REQUIRED False)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)
set(CMAKE_C_STANDARD 17) # Not really needed but helps ensure builds are more consistent

### Initial setup ###

if(NOT CMAKE_BUILD_TYPE)
	#options: Debug, Release, RelWithDebInfo, MinSizeRel
	set(CMAKE_BUILD_TYPE "Release")
endif()

# Global CMake configuration
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
set(BUILD_TESTING OFF CACHE BOOL "" FORCE) # enable_testing() doesn't care about this setting

# General compiler flags
if(MSVC AND NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang")
	# Note: specifying --parallel on the command line is probably better practice,
	# but then Visual Studio wouldn't get the /MP flag
	add_compile_options(/MP)
	# Make MSVC behave like everyone else:
	add_compile_options(/Zc:__cplusplus)
	add_compile_options(/volatile:iso)
else()
	#TODO
endif()

# Instruction set
if(MSVC AND NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang")
	set(COMPILER_MARCH_FLAGS "/arch:SSE4.2")
	# ARM: /arch:armv8.1 (8.0 is the default)
	if(Q4B_ENABLE_SNAPPY)
		# Snappy doesn't detect instruction set correctly (MSVC's problem). Disable these if you use x86-64 baseline:
		# (Since the variables already exist, CMake won't bother with check_cxx_source_compiles()... CMake is a strange language)
		set(SNAPPY_HAVE_SSSE3 ON CACHE BOOL "" FORCE)
		set(SNAPPY_HAVE_X86_CRC32 ON CACHE BOOL "" FORCE)
		# Enable this if you use /arch:AVX2 (x86-64-v3):
		set(SNAPPY_HAVE_BMI2 OFF CACHE BOOL "" FORCE)
		# ARM: These can probably be unconditionally enabled:
		set(SNAPPY_HAVE_NEON_CRC32 OFF CACHE BOOL "" FORCE)
		set(SNAPPY_HAVE_NEON OFF CACHE BOOL "" FORCE)
		# RISC-V: MSVC doesn't support this but setting these reduces CMake's workload:
		set(SNAPPY_RVV_1 OFF CACHE BOOL "" FORCE)
		set(SNAPPY_RVV_0_7 OFF CACHE BOOL "" FORCE)
	endif()
	# More macros since MSVC doesn't define them:
	add_compile_definitions(__SSE__=1)
	add_compile_definitions(__SSE2__=1)
	add_compile_definitions(__SSE3__=1)
	add_compile_definitions(__SSSE3__=1)
	add_compile_definitions(__SSE4_1__=1)
	add_compile_definitions(__SSE4_2__=1)
else()
	set(COMPILER_MARCH_FLAGS "-march=x86-64-v2")
	# ARM: -march=armv8.1-a
endif()

set(CMAKE_C_FLAGS     "${CMAKE_C_FLAGS} ${COMPILER_MARCH_FLAGS}")
set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} ${COMPILER_MARCH_FLAGS}")

# CMake cannot target something that hasn't been declared yet, so this has to happen now
add_library(${PROJECT_LIB_NAME})
set_target_properties(${PROJECT_LIB_NAME} PROPERTIES OUTPUT_NAME ${PROJECT_NAME} PREFIX lib)

### Add all the libraries ###

if(Q4B_BUILD_GUI)
	set(SDL_AUDIO    OFF CACHE BOOL "" FORCE)
	set(SDL_VIDEO    ON  CACHE BOOL "" FORCE)
	set(SDL_GPU      OFF CACHE BOOL "" FORCE) # Needed by ImGui (for GPU-accelerated backends)
	set(SDL_RENDER   ON  CACHE BOOL "" FORCE)
	set(SDL_CAMERA   OFF CACHE BOOL "" FORCE)
	set(SDL_JOYSTICK OFF CACHE BOOL "" FORCE) # Needed by ImGui if enabling gamepad navigation
	set(SDL_HAPTIC   OFF CACHE BOOL "" FORCE)
	set(SDL_HIDAPI   OFF CACHE BOOL "" FORCE)
	set(SDL_POWER    OFF CACHE BOOL "" FORCE)
	set(SDL_SENSOR   OFF CACHE BOOL "" FORCE)
	set(SDL_DIALOG   OFF CACHE BOOL "" FORCE) # Could be useful
	set(SDL_TRAY     OFF CACHE BOOL "" FORCE) # Could be useful

	set(SDL_SHARED OFF CACHE BOOL "" FORCE)
	set(SDL_STATIC ON CACHE BOOL "" FORCE)
	set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
	set(SDL_TESTS OFF CACHE BOOL "" FORCE)
	set(SDL_DISABLE_INSTALL ON CACHE BOOL "" FORCE)
	set(SDL_DISABLE_INSTALL_DOCS ON CACHE BOOL "" FORCE)
	set(SDL_INSTALL_TESTS OFF CACHE BOOL "" FORCE)
	set(SDL_UNIX_CONSOLE_BUILD OFF CACHE BOOL "" FORCE)

	add_subdirectory(Externals/SDL EXCLUDE_FROM_ALL)
	set(SDL_LIB SDL3-static)

	add_library(imgui-lib OBJECT # Object library to avoid exposing it in the regular build dir
		Externals/imgui/imgui.cpp
		Externals/imgui/imgui_demo.cpp
		Externals/imgui/imgui_draw.cpp
		Externals/imgui/imgui_tables.cpp
		Externals/imgui/imgui_widgets.cpp
		Externals/imgui/backends/imgui_impl_sdl3.cpp
		Externals/imgui/backends/imgui_impl_sdlrenderer3.cpp
	)
	set(IMGUI_LIB imgui-lib)
	target_include_directories(${IMGUI_LIB} PRIVATE Externals/imgui Externals/imgui/backends)
	target_link_libraries(${IMGUI_LIB} PRIVATE ${SDL_LIB})
endif()

if(Q4B_ENABLE_LZ4)
	# LZ4_JCC_ERRATUM improves performance of Intel Skylake CPUs
	# by 10-30% at the cost of a few KB. May as well disable by default.
	if(NOT DEFINED LZ4_JCC_ERRATUM)
		set(LZ4_JCC_ERRATUM OFF CACHE BOOL "")
	endif()
	set(LZ4_BUILD_MULTITHREAD ON CACHE BOOL "" FORCE)
	set(LZ4_STATIC_MULTITHREAD ON CACHE BOOL "" FORCE)

	add_subdirectory(Externals/lz4/build/cmake EXCLUDE_FROM_ALL)
	list(APPEND Q4B_SCHEME_LIBS lz4_static)
	target_compile_definitions(${PROJECT_LIB_NAME} PUBLIC Q4B_ENABLE_LZ4)
endif()

if(Q4B_ENABLE_ZSTD)
	set(ZSTD_LEGACY_SUPPORT OFF CACHE BOOL "" FORCE) # Default
	set(ZSTD_MULTITHREAD_SUPPORT ON CACHE BOOL "" FORCE)
	set(ZSTD_BUILD_PROGRAMS OFF CACHE BOOL "" FORCE)
	set(ZSTD_BUILD_CONTRIB OFF CACHE BOOL "" FORCE)
	set(ZSTD_BUILD_TESTS OFF CACHE BOOL "" FORCE)
	set(ZSTD_BUILD_DOCS OFF CACHE BOOL "" FORCE)

	add_subdirectory(Externals/zstd/build/cmake EXCLUDE_FROM_ALL)
	list(APPEND Q4B_SCHEME_LIBS libzstd_static)
	target_compile_definitions(${PROJECT_LIB_NAME} PUBLIC Q4B_ENABLE_ZSTD)
endif()

if(Q4B_ENABLE_BROTLI)
	set(BROTLI_BUILD_TOOLS OFF CACHE BOOL "" FORCE)
	set(BROTLI_BUILD_FOR_PACKAGE OFF CACHE BOOL "" FORCE)
	set(BROTLI_BUNDLED_MODE ON CACHE BOOL "" FORCE)
	set(BROTLI_DISABLE_TESTS ON CACHE BOOL "" FORCE)

	add_subdirectory(Externals/brotli EXCLUDE_FROM_ALL)
	list(APPEND Q4B_SCHEME_LIBS ${BROTLI_LIBRARIES})
	target_compile_definitions(${PROJECT_LIB_NAME} PUBLIC Q4B_ENABLE_BROTLI)
endif()

if(Q4B_ENABLE_SNAPPY)
	set(SNAPPY_BUILD_TESTS OFF CACHE BOOL "" FORCE)
	set(SNAPPY_BUILD_BENCHMARKS OFF CACHE BOOL "" FORCE)
	set(SNAPPY_FUZZING_BUILD OFF CACHE BOOL "" FORCE)
	set(SNAPPY_REQUIRE_AVX  OFF CACHE BOOL "" FORCE) # Disabled by default, merely sets compiler arch flags
	set(SNAPPY_REQUIRE_AVX2 OFF CACHE BOOL "" FORCE) # Same
	set(SNAPPY_INSTALL OFF CACHE BOOL "" FORCE)

	add_subdirectory(Externals/snappy EXCLUDE_FROM_ALL)
	list(APPEND Q4B_SCHEME_LIBS snappy)
	target_compile_definitions(${PROJECT_LIB_NAME} PUBLIC Q4B_ENABLE_SNAPPY)
endif()

if(Q4B_ENABLE_ZLIB)
	set(ZLIB_COMPAT OFF CACHE BOOL "" FORCE) # Default
	set(ZLIB_ALIASES OFF CACHE BOOL "" FORCE)
	set(WITH_GZFILEOP OFF CACHE BOOL "" FORCE)
	set(WITH_GTEST OFF CACHE BOOL "" FORCE)
	set(WITH_BENCHMARKS OFF CACHE BOOL "" FORCE) # Default
	set(INSTALL_UTILS OFF CACHE BOOL "" FORCE) # Default

	add_subdirectory(Externals/zlib-ng EXCLUDE_FROM_ALL)
	list(APPEND Q4B_SCHEME_LIBS zlib-ng-static)
	target_compile_definitions(${PROJECT_LIB_NAME} PUBLIC Q4B_ENABLE_ZLIB)
endif()

if(Q4B_ENABLE_LZMA)
	# MicroLZMA is a different compression algorithm
	set(XZ_MICROLZMA_ENCODER OFF CACHE BOOL "" FORCE)
	set(XZ_MICROLZMA_DECODER OFF CACHE BOOL "" FORCE)
	# LZMA1 is required by LZMA2
	set(XZ_LZIP_DECODER ON CACHE BOOL "" FORCE) # Default
	# Tools
	set(XZ_TOOL_XZDEC OFF CACHE BOOL "" FORCE)
	set(XZ_TOOL_LZMADEC OFF CACHE BOOL "" FORCE)
	set(XZ_TOOL_LZMAINFO OFF CACHE BOOL "" FORCE)
	set(XZ_TOOL_XZ OFF CACHE BOOL "" FORCE)
	set(XZ_TOOL_SYMLINKS OFF CACHE BOOL "" FORCE)
	set(XZ_TOOL_SYMLINKS_LZMA OFF CACHE BOOL "" FORCE)
	set(XZ_TOOL_SCRIPTS OFF CACHE BOOL "" FORCE)
	set(XZ_DOXYGEN OFF CACHE BOOL "" FORCE) # Default

	add_subdirectory(Externals/xz EXCLUDE_FROM_ALL)
	list(APPEND Q4B_SCHEME_LIBS liblzma)
	target_compile_definitions(${PROJECT_LIB_NAME} PUBLIC Q4B_ENABLE_LZMA)
	target_include_directories(${PROJECT_LIB_NAME} PRIVATE Externals/xz/src/liblzma/api) # LZMA doesn't add its includes

	if(MSVC)
		# TODO: Not sure this can work
		# target_compile_definitions(liblzma PRIVATE $<$<CONFIG:MinSizeRel>:HAVE_SMALL>)
	else()
		if(CMAKE_BUILD_TYPE STREQUAL "MinSizeRel")
			set(XZ_SMALL ON CACHE BOOL "" FORCE)
		else()
			set(XZ_SMALL OFF CACHE BOOL "" FORCE)
		endif()
	endif()
endif()

if(Q4B_ENABLE_STB)
	target_include_directories(${PROJECT_LIB_NAME} PRIVATE Externals/stb_compress)
	target_compile_definitions(${PROJECT_LIB_NAME} PUBLIC Q4B_ENABLE_STB)
endif()

# These don't work because the packages don't provide the CMake files to find their libs/dirs, or something:
#[[
find_package(SDL3 3.4.0 REQUIRED COMPONENTS video render OPTIONAL_COMPONENTS gpu joystick)
find_package(lz4 1.8.0 REQUIRED)
find_package(zstd 1.5.0 REQUIRED)
find_package(brotli 1.1.1 REQUIRED)
find_package(snappy 1.2.1 REQUIRED)
find_package(zlib-ng 2.3.2 REQUIRED)
find_package(xz 5.6.2 REQUIRED)
#]]

### Projects ###

target_sources(${PROJECT_LIB_NAME} PRIVATE
	_source/app/compression_info.cpp
	_source/lib/compression_data.cpp
	_source/q4b.cpp
	_source/q4b_helpers.cpp
	Externals/xxHash/xxhash.c
)

target_include_directories(${PROJECT_LIB_NAME} PUBLIC Externals/xxHash) # xxHash is used in q4b.hpp
target_link_libraries(${PROJECT_LIB_NAME} PRIVATE ${Q4B_SCHEME_LIBS})

# Disable exceptions on the lib
if(MSVC AND NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang")
	target_compile_options(${PROJECT_LIB_NAME} PRIVATE /EHs-c-)
	target_compile_options(${PROJECT_LIB_NAME} PRIVATE /wd4530) # Disable the warning about exceptions
	# TODO: This prints out warnings about /EHs-c- overriding the default (D9025).
	# In typical CMake fashion, this isn't easily fixable. I think the only thing
	# that would work is globally removing /EHsc from the flags then conditionally
	# enabling it for the targets that use it.
else()
	target_compile_options(${PROJECT_LIB_NAME} PRIVATE -fno-exceptions)
endif()
# Optimize SDL & ImGui for size
if(Q4B_BUILD_GUI)
	if(MSVC AND NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang")
		target_compile_options(${SDL_LIB}   PRIVATE /O2s)
		target_compile_options(${IMGUI_LIB} PRIVATE /O2s /EHs-c-)
	else()
		target_compile_options(${SDL_LIB}   PRIVATE -Os)
		target_compile_options(${IMGUI_LIB} PRIVATE -Os -fno-exceptions)
	endif()
endif()

add_executable(${PROJECT_NAME}
	_source/main_cli.cpp
)

add_executable(${PROJECT_GUI_NAME}
	_source/gui/gui_data.cpp
	_source/main_gui.cpp
)

# Executable icon:
if(WIN32)
	target_sources(${PROJECT_GUI_NAME} PRIVATE _source/gui/${PROJECT_NAME}.rc)
endif()
# Visual Studio startup project:
if(Q4B_BUILD_GUI)
	set_property(DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR} PROPERTY VS_STARTUP_PROJECT ${PROJECT_GUI_NAME})
else()
	set_property(DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR} PROPERTY VS_STARTUP_PROJECT ${PROJECT_NAME})
endif()
# Visual Studio running directory set to the source root:
set_target_properties(${PROJECT_NAME}     PROPERTIES VS_DEBUGGER_WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}")
set_target_properties(${PROJECT_GUI_NAME} PROPERTIES VS_DEBUGGER_WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}")
# Disable the console window:
# set_target_properties(${PROJECT_GUI_NAME} PROPERTIES WIN32_EXECUTABLE ON)

target_include_directories(${PROJECT_NAME}     PRIVATE Externals/CLI11/include)
target_include_directories(${PROJECT_GUI_NAME} PRIVATE Externals/imgui Externals/imgui/backends)

target_link_libraries(${PROJECT_NAME}     PRIVATE ${PROJECT_LIB_NAME})
target_link_libraries(${PROJECT_GUI_NAME} PRIVATE ${PROJECT_LIB_NAME} ${IMGUI_LIB} ${SDL_LIB})

### Tests! ##

if(Q4B_BUILD_TESTS)
enable_testing()

set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
add_subdirectory(Externals/googletest EXCLUDE_FROM_ALL)

add_executable(${PROJECT_TESTS_NAME}
	tests/archive.cpp
)

set_target_properties(${PROJECT_TESTS_NAME} PROPERTIES VS_DEBUGGER_WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}")

target_link_libraries(${PROJECT_TESTS_NAME} PRIVATE ${PROJECT_LIB_NAME} GTest::gtest_main)

if(Q4B_ADVANCED_TESTS)
	target_compile_definitions(${PROJECT_TESTS_NAME} PRIVATE Q4B_ADVANCED_TESTS=1)
endif()

include(GoogleTest)
gtest_discover_tests(${PROJECT_TESTS_NAME})
endif() #Q4B_BUILD_TESTS
