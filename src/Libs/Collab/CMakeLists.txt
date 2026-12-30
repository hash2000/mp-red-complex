message(STATUS "> Build Collab")

set(Collab-Sources
	${RedComplex_SOURCE_DIR}/src/Libs/Collab
)

file(GLOB_RECURSE SRCS CONFIGURE_DEPENDS ${Collab-Sources}/*.cpp)

qt_add_library(RedComplexCollab STATIC
	${SRCS}
)

set_target_properties(RedComplexCollab PROPERTIES CMAKE_AUTOMOC ON)

target_link_libraries(RedComplexCollab
	PUBLIC
		Qt6::Core
		RedComplexNet
		RedComplexIdentity
		RedComplexReplica
	PRIVATE
		unofficial-sodium::sodium
)

target_include_directories(RedComplexCollab PRIVATE ${SODIUM_INCLUDE_DIRS})
