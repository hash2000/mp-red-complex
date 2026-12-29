cmake_minimum_required(VERSION 4.1)

project(TestCollabWhiteboard LANGUAGES CXX)

find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets Test)

add_executable(TestCollabWhiteboard
	test_collab_whiteboard.cpp
)

set_target_properties(TestCollabWhiteboard PROPERTIES CMAKE_AUTOMOC ON)

target_include_directories(TestCollabWhiteboard PRIVATE
	${CMAKE_SOURCE_DIR}/src
	${CMAKE_SOURCE_DIR}/tests
)

target_link_libraries(TestCollabWhiteboard PRIVATE
	Qt6::Core
	Qt6::Gui
	Qt6::Widgets
	Qt6::Test
	RedComplexCollabModule
	RedComplexTextEditorModule
	RedComplexDocumentsUI
	RedComplexEngine
	RedComplexDatabaseModule
	RedComplexBaseWidgets
	RedComplexResources
)

target_compile_definitions(TestCollabWhiteboard PRIVATE
	REDCOMPLEX_CONFIGURATIONS_DIR="${CMAKE_SOURCE_DIR}/src/Configurations"
)

add_test(NAME TestCollabWhiteboard COMMAND TestCollabWhiteboard)
