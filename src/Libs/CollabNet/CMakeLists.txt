message(STATUS "> Build CollabNet (cross-platform non-UI CollabNetworkService)")

qt_add_library(RedComplexCollabNet STATIC
	collab_network_service.h
	collab_network_service.cpp
	collab_options.h
	collab_options.cpp
)

set_target_properties(RedComplexCollabNet PROPERTIES
	CMAKE_AUTOMOC ON
	CMAKE_AUTORCC ON
	CMAKE_AUTOUIC ON
)

target_include_directories(RedComplexCollabNet PUBLIC ${RedComplex_SOURCE_DIR}/src)

target_link_libraries(RedComplexCollabNet
	PUBLIC
		Qt6::Core
		RedComplexNet
		RedComplexCollab
		RedComplexIdentity
		RedComplexEngineAbstractions
	PRIVATE
		RedComplexDiag
		unofficial-sodium::sodium
)

target_include_directories(RedComplexCollabNet PRIVATE ${SODIUM_INCLUDE_DIRS})
