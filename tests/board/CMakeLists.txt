cmake_minimum_required(VERSION 4.1)

project(TestBoard LANGUAGES CXX)

find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets Test)

add_executable(TestBoard
	test_board.cpp
)

set_target_properties(TestBoard PROPERTIES CMAKE_AUTOMOC ON)

target_include_directories(TestBoard PRIVATE
	${CMAKE_SOURCE_DIR}/src
	${CMAKE_SOURCE_DIR}/tests
	${CMAKE_CURRENT_SOURCE_DIR}
)

target_link_libraries(TestBoard PRIVATE
	Qt6::Core
	Qt6::Gui
	Qt6::Widgets
	Qt6::Test
	RedComplexBoard
)

add_test(NAME TestBoard COMMAND TestBoard)
