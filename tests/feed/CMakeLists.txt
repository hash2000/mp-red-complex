cmake_minimum_required(VERSION 4.1)

project(TestFeed LANGUAGES CXX)

find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets Test)

add_executable(TestFeed
	test_feed.cpp
)

set_target_properties(TestFeed PROPERTIES CMAKE_AUTOMOC ON)

target_include_directories(TestFeed PRIVATE
	${CMAKE_SOURCE_DIR}/src
	${CMAKE_SOURCE_DIR}/tests
	${CMAKE_CURRENT_SOURCE_DIR}
)

target_link_libraries(TestFeed PRIVATE
	Qt6::Core
	Qt6::Gui
	Qt6::Widgets
	Qt6::Test
	RedComplexFeed
)

add_test(NAME TestFeed COMMAND TestFeed)

add_executable(TestMarkdown
	test_markdown.cpp
)

set_target_properties(TestMarkdown PROPERTIES CMAKE_AUTOMOC ON)

target_include_directories(TestMarkdown PRIVATE
	${CMAKE_SOURCE_DIR}/src
	${CMAKE_CURRENT_SOURCE_DIR}
)

target_link_libraries(TestMarkdown PRIVATE
	Qt6::Core
	Qt6::Gui
	Qt6::Widgets
	Qt6::Test
	RedComplexFeed
)

add_test(NAME TestMarkdown COMMAND TestMarkdown)
