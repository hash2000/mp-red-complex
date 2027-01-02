message(STATUS "> Build DiagnosticsModule")
find_package(ZLIB REQUIRED)

set(DiagnosticsModule-Sources
	${RedComplex_SOURCE_DIR}/src/Content/DiagnosticsModule
)

file(GLOB_RECURSE SRCS ${DiagnosticsModule-Sources}/*.cpp)
list(FILTER SRCS EXCLUDE REGEX "/tests/")

qt_add_library(RedComplexDiagnosticsModule STATIC
	${SRCS}
)

set_target_properties(RedComplexDiagnosticsModule PROPERTIES CMAKE_AUTOMOC ON)
set_target_properties(RedComplexDiagnosticsModule PROPERTIES CMAKE_AUTORCC ON)
set_target_properties(RedComplexDiagnosticsModule PROPERTIES CMAKE_AUTOUIC ON)

target_link_libraries(RedComplexDiagnosticsModule
	PRIVATE
		RedComplexConsoleModule
		Qt6::Core
		Qt6::Gui
		Qt6::Widgets

		RedComplexEngine
		RedComplexDocumentsUI
		RedComplexDiag
		RedComplexBase
		RedComplexResources
)

find_package(Qt6 REQUIRED COMPONENTS Test)

# Служба диагностики, команда `diag` и виджет состояния.
qt_add_executable(TestDiagnostics tests/test_diagnostics.cpp)

target_link_libraries(TestDiagnostics PRIVATE
	Qt6::Core
	Qt6::Gui
	Qt6::Widgets
	Qt6::Test

	RedComplexDiagnosticsModule
	RedComplexEngine
	RedComplexDocumentsUI
	RedComplexDiag
	RedComplexResources
	RedComplexBase
	ZLIB::ZLIB
)

set_target_properties(TestDiagnostics PROPERTIES CMAKE_AUTOMOC ON)

# Тест проверяет оформление вкладки документа в эталонной теме.
target_compile_definitions(TestDiagnostics PRIVATE
	REDCOMPLEX_CONFIGURATIONS_DIR="${CMAKE_SOURCE_DIR}/src/Configurations"
)
