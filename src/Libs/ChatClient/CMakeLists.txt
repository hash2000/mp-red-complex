message(STATUS "> Build ChatClient (cross-platform chat session, Qt Core only)")

qt_add_library(RedComplexChatClient STATIC
	chat_client_types.h
	chat_client_scheduler.h
	chat_client_scheduler.cpp
	chat_network_gateway.h
	chat_network_gateway.cpp
	collab_network_gateway.h
	collab_network_gateway.cpp
	chat_client_session.h
	chat_client_session.cpp
)

set_target_properties(RedComplexChatClient PROPERTIES
	CMAKE_AUTOMOC ON
	CMAKE_AUTORCC ON
)

target_include_directories(RedComplexChatClient PUBLIC ${RedComplex_SOURCE_DIR}/src)

target_link_libraries(RedComplexChatClient
	PUBLIC
		Qt6::Core
		RedComplexCollab
		RedComplexChatStore
		RedComplexNet
		RedComplexIdentity
	PRIVATE
		Qt6::Network
		RedComplexCollabNet
		RedComplexEngine
		unofficial-sodium::sodium
)

target_include_directories(RedComplexChatClient PRIVATE ${SODIUM_INCLUDE_DIRS})
