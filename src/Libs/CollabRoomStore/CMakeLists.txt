message(STATUS "> Build CollabRoomStore (SQLCipher room store, Qt Core only)")

qt_add_library(RedComplexCollabRoomStore STATIC
	sqlcipher_room_store.h
	sqlcipher_room_store.cpp
)

set_target_properties(RedComplexCollabRoomStore PROPERTIES
	AUTOMOC ON
)

target_include_directories(RedComplexCollabRoomStore PUBLIC ${RedComplex_SOURCE_DIR}/src)

target_link_libraries(RedComplexCollabRoomStore
	PUBLIC
		Qt6::Core
		RedComplexCollab
	PRIVATE
		sqlcipher::sqlcipher
)
