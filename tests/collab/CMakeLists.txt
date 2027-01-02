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

add_executable(TestCollabNetwork
	test_collab_network.cpp
)

set_target_properties(TestCollabNetwork PROPERTIES CMAKE_AUTOMOC ON)

target_include_directories(TestCollabNetwork PRIVATE
	${CMAKE_SOURCE_DIR}/src
	${CMAKE_SOURCE_DIR}/tests
)

add_dependencies(TestCollabNetwork CollabRoom)

target_link_libraries(TestCollabNetwork PRIVATE
	Qt6::Core
	Qt6::Gui
	Qt6::Widgets
	Qt6::Test
	CollabRoomServerCore
	RedComplexCollabRoomStore
	RedComplexChatClientModule
	RedComplexCollabModule
	RedComplexDocumentsUI
	RedComplexCollab
	RedComplexNet
	RedComplexIdentity
	RedComplexEngine
	RedComplexResources
	RedComplexDiag
)

target_compile_definitions(TestCollabNetwork PRIVATE
	REDCOMPLEX_CONFIGURATIONS_DIR="${CMAKE_SOURCE_DIR}/src/Configurations"
	COLLAB_ROOM_EXE="$<TARGET_FILE:CollabRoom>"
)

add_test(NAME TestCollabNetwork COMMAND TestCollabNetwork)

add_executable(TestCollabBridge
	test_collab_bridge.cpp
)

set_target_properties(TestCollabBridge PROPERTIES CMAKE_AUTOMOC ON)

target_include_directories(TestCollabBridge PRIVATE
	${CMAKE_SOURCE_DIR}/src
	${CMAKE_SOURCE_DIR}/tests
)

target_link_libraries(TestCollabBridge PRIVATE
	Qt6::Core
	Qt6::Gui
	Qt6::Widgets
	Qt6::Network
	Qt6::Test
	RedComplexCollabModule
	RedComplexChatClientModule
	RedComplexCollabRoomStore
	RedComplexCollabNet
	RedComplexCollab
	RedComplexNet
	RedComplexIdentity
	RedComplexEngine
	RedComplexResources
)

add_test(NAME TestCollabBridge COMMAND TestCollabBridge)
