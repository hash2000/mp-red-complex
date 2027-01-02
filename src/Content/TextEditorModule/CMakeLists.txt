message(STATUS "> Build TextEditorModule")

set(TextEditorModule-Sources
	${RedComplex_SOURCE_DIR}/src/Content/TextEditorModule
)

file(GLOB_RECURSE SRCS ${TextEditorModule-Sources}/*.cpp)
list(FILTER SRCS EXCLUDE REGEX "/tests/")

# Заголовки с Q_OBJECT добавляем явно: AUTOMOC собирает moc по списку
# исходников цели, а GLOB выше перечисляет только .cpp.
set(TextEditorModule-Headers
	${TextEditorModule-Sources}/documents/highlighting_rules_document.h
	${TextEditorModule-Sources}/documents/paged_text_document.h
	${TextEditorModule-Sources}/services/text_cache_service.h
	${TextEditorModule-Sources}/widgets/highlighting_rules_widget.h
)

qt_add_library(RedComplexTextEditorModule STATIC
	${SRCS}
	${TextEditorModule-Headers}
)

set_target_properties(RedComplexTextEditorModule PROPERTIES CMAKE_AUTOMOC ON)
set_target_properties(RedComplexTextEditorModule PROPERTIES CMAKE_AUTORCC ON)
set_target_properties(RedComplexTextEditorModule PROPERTIES CMAKE_AUTOUIC ON)

target_link_libraries(RedComplexTextEditorModule
	PRIVATE
		RedComplexConsoleModule
		Qt6::Core
		Qt6::Gui
		Qt6::Widgets
		Qt6::Concurrent
		Qt6::Core5Compat

		yaml-cpp::yaml-cpp

		RedComplexBaseWidgets
		RedComplexEngine
		RedComplexDocumentsUI
		RedComplexDatabaseModule
)

find_package(Qt6 REQUIRED COMPONENTS Test)

# Команды буферов контекста: ContextBuffer и `buffer`, `buffer-cursor`,
# `buffer-edit`, `buffer-read`.
qt_add_executable(TestBufferCommands tests/test_buffer_commands.cpp)
target_link_libraries(TestBufferCommands PRIVATE
	Qt6::Core
	Qt6::Gui
	Qt6::Widgets
	Qt6::Test

	RedComplexTextEditorModule
	RedComplexEngine
	RedComplexResources
	RedComplexBase
)
set_target_properties(TestBufferCommands PROPERTIES CMAKE_AUTOMOC ON)
