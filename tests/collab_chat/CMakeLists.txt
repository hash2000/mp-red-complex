cmake_minimum_required(VERSION 4.1)

project(TestCollabChat LANGUAGES CXX)

find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets Test)

add_executable(TestCollabChat
	test_collab_chat.cpp
)

set_target_properties(TestCollabChat PROPERTIES CMAKE_AUTOMOC ON)

target_include_directories(TestCollabChat PRIVATE
	${CMAKE_SOURCE_DIR}/src
)

target_link_libraries(TestCollabChat PRIVATE
	Qt6::Core
	Qt6::Gui
	Qt6::Widgets
	Qt6::Test
	RedComplexCollabChat
)

add_test(NAME TestCollabChat COMMAND TestCollabChat)
