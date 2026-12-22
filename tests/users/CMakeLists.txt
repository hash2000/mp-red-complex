cmake_minimum_required(VERSION 4.1)

project(TestUsers LANGUAGES CXX)

find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets Test)

add_executable(TestUsers
	test_users.cpp
)

set_target_properties(TestUsers PROPERTIES CMAKE_AUTOMOC ON)

target_include_directories(TestUsers PRIVATE
	${CMAKE_SOURCE_DIR}/src
)

target_link_libraries(TestUsers PRIVATE
	Qt6::Core
	Qt6::Gui
	Qt6::Widgets
	Qt6::Test
	RedComplexUsersModule
	RedComplexCollabModule
	RedComplexDatabaseModule
	RedComplexDocumentsUI
	RedComplexEngine
	RedComplexResources
	RedComplexBase
)

add_test(NAME TestUsers COMMAND TestUsers)
