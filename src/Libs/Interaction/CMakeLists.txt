message(STATUS "> Build Interaction")

set(CMAKE_AUTOMOC ON)

set(Interaction-Sources
	${RedComplex_SOURCE_DIR}/src/Libs/Interaction
)

file(GLOB_RECURSE SRCS ${Interaction-Sources}/*.cpp)

qt_add_library(RedComplexInteraction STATIC
	${SRCS}
)

target_link_libraries(RedComplexInteraction
	PRIVATE
		Qt6::Core
		Qt6::Gui
)
