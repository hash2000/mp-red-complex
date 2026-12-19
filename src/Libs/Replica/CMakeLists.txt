message(STATUS "> Build Replica")

set(Replica-Sources
	${RedComplex_SOURCE_DIR}/src/Libs/Replica
)

file(GLOB_RECURSE SRCS ${Replica-Sources}/*.cpp)

qt_add_library(RedComplexReplica STATIC
	${SRCS}
)

set_target_properties(RedComplexReplica PROPERTIES CMAKE_AUTOMOC ON)

target_link_libraries(RedComplexReplica
	PUBLIC
		Qt6::Core
)

target_include_directories(RedComplexReplica PUBLIC
	${RedComplex_SOURCE_DIR}/src
)
