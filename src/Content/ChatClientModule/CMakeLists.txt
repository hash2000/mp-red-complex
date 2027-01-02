message(STATUS "> Build ChatClientModule (единый chat-only модуль: store + session + UI)")

file(GLOB CHAT_MODULE_SOURCES CONFIGURE_DEPENDS
	${CMAKE_CURRENT_SOURCE_DIR}/store/*.h
	${CMAKE_CURRENT_SOURCE_DIR}/store/*.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/session/*.h
	${CMAKE_CURRENT_SOURCE_DIR}/session/*.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/widgets/*.h
	${CMAKE_CURRENT_SOURCE_DIR}/widgets/*.cpp
)

qt_add_library(RedComplexChatClientModule STATIC ${CHAT_MODULE_SOURCES})

set_target_properties(RedComplexChatClientModule PROPERTIES
	AUTOMOC ON
	AUTOUIC ON
	AUTORCC ON
	POSITION_INDEPENDENT_CODE ON
)

target_link_libraries(RedComplexChatClientModule
	PUBLIC
		Qt6::Core
		Qt6::Gui
		Qt6::Widgets
		Qt6::Network
		RedComplexCollab
		RedComplexChatWidgets
		RedComplexNet
		RedComplexFeed
		RedComplexIdentity
	PRIVATE
		RedComplexCollabNet
		RedComplexEngineAbstractions
		RedComplexUserAuth
		RedComplexResources
		unofficial-sodium::sodium
)

target_include_directories(RedComplexChatClientModule PRIVATE ${SODIUM_INCLUDE_DIRS})
