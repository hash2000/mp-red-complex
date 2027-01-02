message(STATUS "> Build DirectoryExplorerModule")

set(DirectoryExplorerModule-Sources
	${RedComplex_SOURCE_DIR}/src/Content/DirectoryExplorerModule
)

file(GLOB_RECURSE SRCS ${DirectoryExplorerModule-Sources}/*.cpp)
list(FILTER SRCS EXCLUDE REGEX "/tests/")
if(NOT "${DirectoryExplorerModule-Sources}/widgets/explorer_columns_editor.cpp" IN_LIST SRCS)
	list(APPEND SRCS ${DirectoryExplorerModule-Sources}/widgets/explorer_columns_editor.cpp)
endif()
if(NOT "${DirectoryExplorerModule-Sources}/documents/single_explorer_document.cpp" IN_LIST SRCS)
	list(APPEND SRCS ${DirectoryExplorerModule-Sources}/documents/single_explorer_document.cpp)
endif()

find_package(ZLIB REQUIRED)

qt_add_library(RedComplexDirectoryExplorerModule STATIC
	${SRCS}
	# Заголовки с Q_OBJECT добавляем явно: AUTOMOC собирает moc по списку
	# исходников цели, а GLOB выше перечисляет только .cpp.
	${DirectoryExplorerModule-Sources}/documents/dual_explorer_document/transfer_dialog.h
)

set_target_properties(RedComplexDirectoryExplorerModule PROPERTIES CMAKE_AUTOMOC ON)
set_target_properties(RedComplexDirectoryExplorerModule PROPERTIES CMAKE_AUTORCC ON)
set_target_properties(RedComplexDirectoryExplorerModule PROPERTIES CMAKE_AUTOUIC ON)

target_link_libraries(RedComplexDirectoryExplorerModule
	PRIVATE
		RedComplexConsoleModule
		Qt6::Core
		Qt6::Gui
		Qt6::Widgets
		Qt6::Network

		RedComplexEngine
		RedComplexDocumentsUI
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
