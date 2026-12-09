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
		Qt6::Network

		ZLIB::ZLIB
)

if(WIN32)
	# MiniDumpWriteDump для аварийных дампов.
	target_link_libraries(RedComplexDiag PRIVATE dbghelp)
endif()
