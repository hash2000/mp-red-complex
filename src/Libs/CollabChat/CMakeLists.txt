message(STATUS "> Build CollabChat")

set(CollabChat-Sources
	${RedComplex_SOURCE_DIR}/src/Libs/CollabChat
)

file(GLOB_RECURSE SRCS ${CollabChat-Sources}/*.cpp)

qt_add_library(RedComplexCollabChat STATIC
	${SRCS}
)

set_target_properties(RedComplexCollabChat PROPERTIES CMAKE_AUTOMOC ON)

target_link_libraries(RedComplexCollabChat
	PUBLIC
		Qt6::Core
		Qt6::Gui
		Qt6::Widgets
		RedComplexBaseWidgets
	PRIVATE
		yaml-cpp::yaml-cpp
)
