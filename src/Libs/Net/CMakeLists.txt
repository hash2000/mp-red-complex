message(STATUS "> Build Net")

set(Net-Sources
	${RedComplex_SOURCE_DIR}/src/Libs/Net
)

file(GLOB_RECURSE SRCS ${Net-Sources}/*.cpp)

qt_add_library(RedComplexNet STATIC
	${SRCS}
)

set_target_properties(RedComplexNet PROPERTIES CMAKE_AUTOMOC ON)

target_include_directories(RedComplexNet
	PUBLIC
		${RedComplex_SOURCE_DIR}/src
)

target_link_libraries(RedComplexNet
	PUBLIC
		Qt6::Core
		Qt6::Network
	PRIVATE
		RedComplexIdentity
)
