message(STATUS "> Build CollabModule")

find_package(ZLIB REQUIRED)

set(CollabModule-Sources
	${RedComplex_SOURCE_DIR}/src/Content/CollabModule
)

file(GLOB_RECURSE SRCS CONFIGURE_DEPENDS ${CollabModule-Sources}/*.cpp)
list(FILTER SRCS EXCLUDE REGEX "/tests/")
list(FILTER SRCS EXCLUDE REGEX "/chat/")
list(FILTER SRCS EXCLUDE REGEX "services/collab_network_service\.cpp$")
list(FILTER SRCS EXCLUDE REGEX "services/collab_options\.cpp$")

qt_add_resources(COLLAB_DEV_TLS_RCC_SOURCES collab_module_resources.qrc)

qt_add_library(RedComplexCollabModule STATIC
	${SRCS}
	${COLLAB_DEV_TLS_RCC_SOURCES}
)

set_target_properties(RedComplexCollabModule PROPERTIES CMAKE_AUTOMOC ON)
set_target_properties(RedComplexCollabModule PROPERTIES CMAKE_AUTORCC ON)
set_target_properties(RedComplexCollabModule PROPERTIES CMAKE_AUTOUIC ON)

target_link_libraries(RedComplexCollabModule
	PRIVATE
		Qt6::Core
		Qt6::Gui
		Qt6::Widgets

		RedComplexEngine
		RedComplexDocumentsUI
		RedComplexNet
		RedComplexReplica
		RedComplexCollab
		RedComplexBoard
		RedComplexFeed
		RedComplexDatabaseModule
		RedComplexBaseWidgets
		RedComplexUsersModule
		RedComplexBase
		RedComplexResources
		RedComplexDiag
		RedComplexIdentity
		unofficial-sodium::sodium
		ZLIB::ZLIB
)

target_link_libraries(RedComplexCollabModule PUBLIC RedComplexCollabNet RedComplexChatWidgets)
target_link_libraries(RedComplexCollabModule PRIVATE RedComplexCollabRoomStore)

target_include_directories(RedComplexCollabModule PRIVATE ${SODIUM_INCLUDE_DIRS})
