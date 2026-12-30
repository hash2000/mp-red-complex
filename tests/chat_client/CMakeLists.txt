cmake_minimum_required(VERSION 4.1)

project(TestChatClient LANGUAGES CXX)

find_package(Qt6 REQUIRED COMPONENTS Core Network Test)

add_executable(TestChatClient
	test_chat_client.cpp
)

set_target_properties(TestChatClient PROPERTIES CMAKE_AUTOMOC ON)

target_include_directories(TestChatClient PRIVATE
	${CMAKE_SOURCE_DIR}/src
	${CMAKE_SOURCE_DIR}/tests
)

target_link_libraries(TestChatClient PRIVATE
	Qt6::Core
	Qt6::Network
	Qt6::Test
	RedComplexChatClient
	RedComplexChatStore
	RedComplexUserAuth
	RedComplexCollab
	RedComplexNet
	RedComplexIdentity
	RedComplexEngine
	CollabRoomServerCore
	sqlcipher::sqlcipher
)

target_compile_definitions(TestChatClient PRIVATE
	RED_TEST_BIP39_WORDLIST="${CMAKE_SOURCE_DIR}/src/Configurations/data/recovery/english.txt"
)

add_test(NAME TestChatClient COMMAND TestChatClient)
