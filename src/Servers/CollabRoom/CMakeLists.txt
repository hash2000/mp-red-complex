message(STATUS "> Build CollabRoom")

add_library(CollabRoomServerCore STATIC
	collab_room_server.cpp
	collab_room_server.h
	sqlcipher_room_store.cpp
	sqlcipher_room_store.h
)

set_target_properties(CollabRoomServerCore PROPERTIES CMAKE_AUTOMOC ON)

target_include_directories(CollabRoomServerCore
	PUBLIC
		${CMAKE_SOURCE_DIR}/src
		${CMAKE_CURRENT_SOURCE_DIR}
)

target_link_libraries(CollabRoomServerCore
	PUBLIC
		Qt6::Core
		Qt6::Network
		RedComplexCollab
		RedComplexNet
		RedComplexIdentity
	PRIVATE
		sqlcipher::sqlcipher
		unofficial-sodium::sodium
)

qt_add_executable(CollabRoom
	main.cpp
)

set_target_properties(CollabRoom PROPERTIES CMAKE_AUTOMOC ON)

target_link_libraries(CollabRoom PRIVATE
	CollabRoomServerCore
	Qt6::Core
	Qt6::Network
	RedComplexCollab
	RedComplexNet
	RedComplexIdentity
)
