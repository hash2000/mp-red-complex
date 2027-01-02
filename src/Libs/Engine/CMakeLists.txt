message(STATUS "> Build Engine (desktop-реализации профиля, bootstrap, SystemOptionsStore и команды system)")

file(GLOB_RECURSE SRCS CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/*.cpp)

qt_add_library(RedComplexEngine STATIC ${SRCS})

set_target_properties(RedComplexEngine PROPERTIES
	AUTOMOC ON
	AUTOUIC ON
	AUTORCC ON
)

target_link_libraries(RedComplexEngine
	PUBLIC
		RedComplexEngineAbstractions
	PRIVATE
		Qt6::Core
		Qt6::Xml
		yaml-cpp::yaml-cpp
		RedComplexResources
		RedComplexBase
		RedComplexDataStream
)
