cmake_minimum_required(VERSION 4.1)

project(TestDiag LANGUAGES CXX)

find_package(Qt6 REQUIRED COMPONENTS Core Test)
find_package(ZLIB REQUIRED)

add_executable(TestDiag
	test_diag.h
	test_diag.cpp
	test_diag_bundle.cpp
)

target_include_directories(TestDiag PRIVATE
	${CMAKE_SOURCE_DIR}/src
	${CMAKE_SOURCE_DIR}/tests
)

target_link_libraries(TestDiag PRIVATE
	Qt6::Core
	Qt6::Test
	ZLIB::ZLIB
	RedComplexDiag
)

add_test(NAME TestDiag COMMAND TestDiag)
