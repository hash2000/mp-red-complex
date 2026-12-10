cmake_minimum_required(VERSION 4.1)

project(TestNet LANGUAGES CXX)

find_package(Qt6 REQUIRED COMPONENTS Core Network Test)

add_executable(TestNet
	test_net.cpp
)

set_target_properties(TestNet PROPERTIES CMAKE_AUTOMOC ON)

target_include_directories(TestNet PRIVATE
	${CMAKE_SOURCE_DIR}/src
)

target_link_libraries(TestNet PRIVATE
	Qt6::Core
	Qt6::Network
	Qt6::Test
	RedComplexNet
	RedComplexIdentity
)

add_test(NAME TestNet COMMAND TestNet)
