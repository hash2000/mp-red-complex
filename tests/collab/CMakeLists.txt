cmake_minimum_required(VERSION 4.1)

project(TestCollab LANGUAGES CXX)

find_package(Qt6 REQUIRED COMPONENTS Core Gui Test)

add_executable(TestCollab
	test_collab.cpp
)

set_target_properties(TestCollab PROPERTIES CMAKE_AUTOMOC ON)

target_include_directories(TestCollab PRIVATE
	${CMAKE_SOURCE_DIR}/src
)

target_link_libraries(TestCollab PRIVATE
	Qt6::Core
	Qt6::Gui
	Qt6::Test
	RedComplexCollab
	RedComplexNet
	RedComplexIdentity
)

add_test(NAME TestCollab COMMAND TestCollab)
