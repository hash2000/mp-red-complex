message(STATUS "> Build Board")

set(Board-Sources
	${RedComplex_SOURCE_DIR}/src/Libs/Board
)

file(GLOB_RECURSE SRCS ${Board-Sources}/*.cpp)

qt_add_library(RedComplexBoard STATIC
	${SRCS}
)

set_target_properties(RedComplexBoard PROPERTIES CMAKE_AUTOMOC ON)

target_link_libraries(RedComplexBoard
	PUBLIC
		Qt6::Core
		Qt6::Gui
		Qt6::Widgets
		RedComplexInteraction
	PRIVATE
		yaml-cpp::yaml-cpp
)
