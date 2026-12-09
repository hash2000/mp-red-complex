message(STATUS "> Build Engine")

set(Engine-Sources
	${RedComplex_SOURCE_DIR}/src/Libs/Engine
)

file(GLOB_RECURSE SRCS ${Engine-Sources}/*.cpp)

qt_add_library(RedComplexEngine STATIC
	${SRCS}
)

set_target_properties(RedComplexEngine PROPERTIES CMAKE_AUTOMOC ON)
set_target_properties(RedComplexEngine PROPERTIES CMAKE_AUTORCC ON)
set_target_properties(RedComplexEngine PROPERTIES CMAKE_AUTOUIC ON)

target_include_directories(RedComplexEngine PRIVATE
	${ZLIB_INCLUDE_DIRS})

target_link_libraries(RedComplexEngine
	PRIVATE
		Qt6::Core
		Qt6::Gui
		Qt6::Xml
		Qt6::Core5Compat

		yaml-cpp::yaml-cpp

		RedComplexBase
		RedComplexDataStream
		RedComplexResources
)
