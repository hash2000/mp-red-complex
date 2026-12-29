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

# Плагин qjpeg подгружается в рантайме, поэтому его транзитивная зависимость
# jpeg62.dll не копируется vcpkg applocal. Без неё рядом с .exe Qt молча
# не загружает JPEG, хотя PNG (прилинкованный к QtGui) продолжает работать.
if(WIN32 AND VCPKG_INSTALLED_DIR AND VCPKG_TARGET_TRIPLET)
	set(RedComplex_PLUGIN_RUNTIME_BIN_DIR
		"${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/bin")
	if(CMAKE_BUILD_TYPE STREQUAL "Debug")
		set(RedComplex_PLUGIN_RUNTIME_BIN_DIR
			"${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/debug/bin")
	endif()
	if(EXISTS "${RedComplex_PLUGIN_RUNTIME_BIN_DIR}/jpeg62.dll")
		set(RedComplex_JPEG_PLUGIN_RUNTIME_DLL
			"${RedComplex_PLUGIN_RUNTIME_BIN_DIR}/jpeg62.dll")
		set(_RedComplexRuntimeDir "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}")
		if(NOT _RedComplexRuntimeDir)
			set(_RedComplexRuntimeDir "${CMAKE_BINARY_DIR}")
		endif()
		file(COPY "${RedComplex_JPEG_PLUGIN_RUNTIME_DLL}"
			DESTINATION "${_RedComplexRuntimeDir}")
		unset(_RedComplexRuntimeDir)
	endif()
endif()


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

