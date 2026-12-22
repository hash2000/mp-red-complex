message(STATUS "> Build Identity")

set(Identity-Sources
	${RedComplex_SOURCE_DIR}/src/Libs/Identity
)

file(GLOB_RECURSE SRCS ${Identity-Sources}/*.cpp)

qt_add_library(RedComplexIdentity STATIC
	${SRCS}
)

set_target_properties(RedComplexIdentity PROPERTIES CMAKE_AUTOMOC ON)

target_include_directories(RedComplexIdentity PRIVATE
	${SODIUM_INCLUDE_DIRS}
)

target_link_libraries(RedComplexIdentity
	PUBLIC
		Qt6::Core
	PRIVATE
		unofficial-sodium::sodium
)
