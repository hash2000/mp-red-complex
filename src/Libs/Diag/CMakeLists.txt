message(STATUS "> Build Diag")

set(Diag-Sources
	${RedComplex_SOURCE_DIR}/src/Libs/Diag
)

file(GLOB_RECURSE SRCS ${Diag-Sources}/*.cpp)

qt_add_library(RedComplexDiag STATIC
	${SRCS}
)

set_target_properties(RedComplexDiag PROPERTIES CMAKE_AUTOMOC ON)

target_link_libraries(RedComplexDiag
	PUBLIC
		Qt6::Core

		ZLIB::ZLIB
)
