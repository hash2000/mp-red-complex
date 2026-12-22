cmake_minimum_required(VERSION 4.1)

project(TestIdentity LANGUAGES CXX)

find_package(Qt6 REQUIRED COMPONENTS Core Test)
find_package(unofficial-sodium CONFIG REQUIRED)

add_executable(TestIdentity
	test_identity.cpp
)

set_target_properties(TestIdentity PROPERTIES CMAKE_AUTOMOC ON)

target_include_directories(TestIdentity PRIVATE
	${CMAKE_SOURCE_DIR}/src
	${SODIUM_INCLUDE_DIRS}
)

target_link_libraries(TestIdentity PRIVATE
	Qt6::Core
	Qt6::Test
	unofficial-sodium::sodium
	RedComplexIdentity
)

add_test(NAME TestIdentity COMMAND TestIdentity)
