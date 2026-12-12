cmake_minimum_required(VERSION 4.1)

project(TestInteraction LANGUAGES CXX)

find_package(Qt6 REQUIRED COMPONENTS Core Gui)

add_executable(TestInteraction
	test_framework.cpp
	test_types.cpp
	test_chain.cpp
	test_box.cpp
	test_view.cpp
)

target_include_directories(TestInteraction PRIVATE
	${CMAKE_SOURCE_DIR}/src
	${CMAKE_SOURCE_DIR}/tests
	${CMAKE_CURRENT_SOURCE_DIR}
)

target_link_libraries(TestInteraction PRIVATE
	Qt6::Core
	Qt6::Gui
	RedComplexInteraction
)

add_test(NAME TestInteraction COMMAND TestInteraction)
