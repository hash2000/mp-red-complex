cmake_minimum_required(VERSION 4.1)

project(TestChatClientUi LANGUAGES CXX)

find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets Test)

add_executable(TestChatWidgets
	test_chat_features.cpp
)
set_target_properties(TestChatWidgets PROPERTIES CMAKE_AUTOMOC ON)
target_include_directories(TestChatWidgets PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(TestChatWidgets PRIVATE
	Qt6::Core
	Qt6::Gui
	Qt6::Widgets
	Qt6::Test
	RedComplexChatWidgets
)
add_test(NAME TestChatWidgets COMMAND TestChatWidgets)

add_executable(TestChatClientUi
	test_chat_client_ui.cpp
)
set_target_properties(TestChatClientUi PROPERTIES CMAKE_AUTOMOC ON)
target_include_directories(TestChatClientUi PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(TestChatClientUi PRIVATE
	Qt6::Core
	Qt6::Gui
	Qt6::Widgets
	Qt6::Test
	RedComplexChatClientUi
	RedComplexChatClient
	RedComplexChatWidgets
	RedComplexChatStore
	RedComplexUserAuth
	RedComplexIdentity
)
target_compile_definitions(TestChatClientUi PRIVATE
	RED_TEST_BIP39_WORDLIST="${CMAKE_SOURCE_DIR}/src/Configurations/data/recovery/english.txt"
)
add_test(NAME TestChatClientUi COMMAND TestChatClientUi)
