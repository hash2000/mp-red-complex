cmake_minimum_required(VERSION 4.1)

project(TestReplica LANGUAGES CXX)

find_package(Qt6 REQUIRED COMPONENTS Core Test)

add_executable(TestReplica
	test_replica.cpp
)

set_target_properties(TestReplica PROPERTIES CMAKE_AUTOMOC ON)

target_include_directories(TestReplica PRIVATE
	${CMAKE_SOURCE_DIR}/src
)

target_link_libraries(TestReplica PRIVATE
	Qt6::Core
	Qt6::Test
	RedComplexReplica
)

add_test(NAME TestReplica COMMAND TestReplica)
