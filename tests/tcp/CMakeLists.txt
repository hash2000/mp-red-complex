cmake_minimum_required(VERSION 4.1)

project(TestTcpTransport LANGUAGES CXX)

find_package(Qt6 REQUIRED COMPONENTS Core Network Test)

add_executable(TestTcpTransport
	test_tcp_transport.cpp
)

set_target_properties(TestTcpTransport PROPERTIES CMAKE_AUTOMOC ON)

target_include_directories(TestTcpTransport PRIVATE
	${CMAKE_SOURCE_DIR}/src
)

target_link_libraries(TestTcpTransport PRIVATE
	Qt6::Core
	Qt6::Network
	Qt6::Test
	RedComplexNet
	RedComplexIdentity
)

target_compile_definitions(TestTcpTransport PRIVATE
	RED_TEST_TCP_FIXTURES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/fixtures"
)

add_test(NAME TestTcpTransport COMMAND TestTcpTransport)
