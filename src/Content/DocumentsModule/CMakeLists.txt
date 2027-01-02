message(STATUS "> Build DocumentsModule")

set(DocumentsModule-Sources
	${RedComplex_SOURCE_DIR}/src/Content/DocumentsModule
)

file(GLOB_RECURSE SRCS ${DocumentsModule-Sources}/*.cpp)
list(FILTER SRCS EXCLUDE REGEX "/tests/")

qt_add_library(RedComplexDocumentsModule STATIC
	${SRCS}
)

set_target_properties(RedComplexDocumentsModule PROPERTIES CMAKE_AUTOMOC ON)
set_target_properties(RedComplexDocumentsModule PROPERTIES CMAKE_AUTORCC ON)
set_target_properties(RedComplexDocumentsModule PROPERTIES CMAKE_AUTOUIC ON)

target_link_libraries(RedComplexDocumentsModule
	PRIVATE
		RedComplexConsoleModule
		Qt6::Core
		Qt6::Gui
		Qt6::Widgets

		RedComplexEngine
		RedComplexDocumentsUI
		RedComplexDatabaseModule
		RedComplexResources
)

find_package(Qt6 REQUIRED COMPONENTS Test)
qt_add_executable(TestDocumentsModule tests/test_documents.cpp)
target_include_directories(TestDocumentsModule PRIVATE
	${CMAKE_SOURCE_DIR}/src
	${CMAKE_SOURCE_DIR}/tests
)
target_link_libraries(TestDocumentsModule PRIVATE
	Qt6::Core
	Qt6::Gui
	Qt6::Widgets
	Qt6::Test

	RedComplexDocumentsModule
	RedComplexEngine
	RedComplexDatabaseModule
	RedComplexResources
)
set_target_properties(TestDocumentsModule PROPERTIES CMAKE_AUTOMOC ON)
target_compile_definitions(TestDocumentsModule PRIVATE
	REDCOMPLEX_CONFIGURATIONS_DIR="${CMAKE_SOURCE_DIR}/src/Configurations"
)
