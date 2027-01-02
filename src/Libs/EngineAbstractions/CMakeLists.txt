message(STATUS "> Build EngineAbstractions (кроссплатформенное ядро команд, контекстов и сервисов)")

file(GLOB_RECURSE SRCS CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/*.cpp)

qt_add_library(RedComplexEngineAbstractions STATIC ${SRCS})

set_target_properties(RedComplexEngineAbstractions PROPERTIES AUTOMOC ON)

target_link_libraries(RedComplexEngineAbstractions
	PUBLIC
		Qt6::Core
		Qt6::Gui
		Qt6::Xml
		RedComplexDataStream
	PRIVATE
		RedComplexBase
		ZLIB::ZLIB
)
