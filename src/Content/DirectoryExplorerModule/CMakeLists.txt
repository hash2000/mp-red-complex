message(STATUS "> Build DirectoryExplorerModule")

set(DirectoryExplorerModule-Sources
	${RedComplex_SOURCE_DIR}/src/Content/DirectoryExplorerModule
)

file(GLOB_RECURSE SRCS ${DirectoryExplorerModule-Sources}/*.cpp)
list(FILTER SRCS EXCLUDE REGEX "/tests/")

find_package(ZLIB REQUIRED)

qt_add_library(RedComplexDirectoryExplorerModule STATIC
	${SRCS}
)

set_target_properties(RedComplexDirectoryExplorerModule PROPERTIES CMAKE_AUTOMOC ON)
set_target_properties(RedComplexDirectoryExplorerModule PROPERTIES CMAKE_AUTORCC ON)
set_target_properties(RedComplexDirectoryExplorerModule PROPERTIES CMAKE_AUTOUIC ON)

target_link_libraries(RedComplexDirectoryExplorerModule
	PRIVATE
		Qt6::Core
		Qt6::Gui
		Qt6::Widgets
		Qt6::Network

		RedComplexEngine
		RedComplexBase
		RedComplexBaseWidgets
		RedComplexResources
		ZLIB::ZLIB
)

find_package(Qt6 REQUIRED COMPONENTS Test)
qt_add_executable(TestDirectoryExplorer tests/test_directory_explorer.cpp)
target_include_directories(TestDirectoryExplorer PRIVATE
	${CMAKE_SOURCE_DIR}/src
	${CMAKE_SOURCE_DIR}/tests
)
target_link_libraries(TestDirectoryExplorer PRIVATE
	Qt6::Core
	Qt6::Gui
	Qt6::Widgets
	Qt6::Test

	RedComplexDirectoryExplorerModule
	RedComplexEngine
	RedComplexBase
	RedComplexBaseWidgets
	RedComplexResources
	ZLIB::ZLIB
)
set_target_properties(TestDirectoryExplorer PROPERTIES CMAKE_AUTOMOC ON)
