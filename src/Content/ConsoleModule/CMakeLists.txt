message(STATUS "> Build ConsoleModule")

set(ConsoleModule-Sources
	${RedComplex_SOURCE_DIR}/src/Content/ConsoleModule
)

file(GLOB_RECURSE SRCS ${ConsoleModule-Sources}/*.cpp)
list(FILTER SRCS EXCLUDE REGEX "/tests/")

qt_add_library(RedComplexConsoleModule STATIC
	${SRCS}
)

set_target_properties(RedComplexConsoleModule PROPERTIES CMAKE_AUTOMOC ON)
set_target_properties(RedComplexConsoleModule PROPERTIES CMAKE_AUTORCC ON)
set_target_properties(RedComplexConsoleModule PROPERTIES CMAKE_AUTOUIC ON)

target_link_libraries(RedComplexConsoleModule
	PRIVATE
		Qt6::Core
		Qt6::Gui
		Qt6::Widgets
		Qt6::Xml

		RedComplexEngine
		RedComplexBase
		RedComplexDataStream
		RedComplexResources
)

if(NOT ANDROID)
	find_package(Qt6 REQUIRED COMPONENTS Test)

	# Команды контекста: `variables`, `variable`, `buffers`.
	qt_add_executable(TestContextCommands tests/test_context_commands.cpp)
	target_link_libraries(TestContextCommands PRIVATE
		Qt6::Core
		Qt6::Gui
		Qt6::Widgets
		Qt6::Test

		RedComplexConsoleModule
		RedComplexEngine
		RedComplexResources
		RedComplexBase
	)
	set_target_properties(TestContextCommands PROPERTIES CMAKE_AUTOMOC ON)
endif()
