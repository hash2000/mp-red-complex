cmake_minimum_required(VERSION 4.1)
cmake_policy(SET CMP0146 NEW)

project(RedComplex LANGUAGES CXX)

if(WIN32)
	# Компилятор ресурсов нужен для значка Launcher.exe.
	enable_language(RC)
endif()

include("cmake/compile.cmake")
include("cmake/modules.cmake")

string(REGEX MATCH "^[^-]+" RedComplex_TARGET_ARCHITECTURE "${VCPKG_TARGET_TRIPLET}" )


include_directories(
	${RedComplex_SOURCE_DIR}/src
	${RedComplex_SOURCE_DIR}/tests
)

message(STATUS "RedComplex_SOURCE_DIR: ${RedComplex_SOURCE_DIR}")

enable_testing()
add_subdirectory(src)
# Служебные цели (IconGenerator) собираются только по требованию.
add_subdirectory(src/Tools)
add_subdirectory(tests)

