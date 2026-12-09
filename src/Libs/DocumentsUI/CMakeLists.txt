message(STATUS "> Build DocumentsUI")

set(DocumentsUI-Sources
	${RedComplex_SOURCE_DIR}/src/Libs/DocumentsUI
)

file(GLOB_RECURSE SRCS ${DocumentsUI-Sources}/*.cpp)

qt_add_library(RedComplexDocumentsUI STATIC
	${SRCS}
)

set_target_properties(RedComplexDocumentsUI PROPERTIES CMAKE_AUTOMOC ON)
set_target_properties(RedComplexDocumentsUI PROPERTIES CMAKE_AUTORCC ON)
set_target_properties(RedComplexDocumentsUI PROPERTIES CMAKE_AUTOUIC ON)

target_link_libraries(RedComplexDocumentsUI
	PUBLIC
		Qt6::Core
		Qt6::Gui
		Qt6::Widgets
		Qt6::Xml
		Qt6::OpenGLWidgets
		Qt6::Core5Compat

		yaml-cpp::yaml-cpp

		RedComplexEngine
		RedComplexDiag
		RedComplexBase
		RedComplexBaseWidgets
		RedComplexDataStream
		RedComplexGraphics
		RedComplexResources
)
