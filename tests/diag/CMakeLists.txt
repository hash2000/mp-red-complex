cmake_minimum_required(VERSION 4.1)

project(TestDiag LANGUAGES CXX)

find_package(Qt6 REQUIRED COMPONENTS Core Network Test)
find_package(ZLIB REQUIRED)

add_executable(TestDiag
	test_diag.h
	test_diag.cpp
	test_diag_bundle.cpp
	test_diag_crash.cpp
	test_metrics.cpp
)

target_include_directories(TestDiag PRIVATE
	${CMAKE_SOURCE_DIR}/src
	${CMAKE_SOURCE_DIR}/tests
)

target_link_libraries(TestDiag PRIVATE
	Qt6::Core
	Qt6::Network
	Qt6::Test
	ZLIB::ZLIB
	RedComplexDiag
)

# Вспомогательный процесс: проверяет, что падение пишет отчёт и дамп.
add_executable(TestCrashHelper crash_helper.cpp)

target_include_directories(TestCrashHelper PRIVATE
	${CMAKE_SOURCE_DIR}/src
)

target_link_libraries(TestCrashHelper PRIVATE
	Qt6::Core
	RedComplexDiag
)

add_dependencies(TestDiag TestCrashHelper)

target_compile_definitions(TestDiag PRIVATE
	TEST_CRASH_HELPER="$<TARGET_FILE:TestCrashHelper>"
)

add_test(NAME TestDiag COMMAND TestDiag)
