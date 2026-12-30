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

if(WIN32)
	# Qt 6 загружает TLS-бэкенд (qopensslbackend) как плагин из каталога tls/ рядом
	# с приложением или из QT_PLUGIN_PATH. Кладём плагины и OpenSSL DLL рядом с
	# CollabRoom.exe, чтобы --transport tcp с TLS работал при запуске без окружения
	# IDE и без вручную заданного QT_PLUGIN_PATH.
	set(CR_TLS_PLUGINS_DIR_DEBUG "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/debug/Qt6/plugins")
	set(CR_TLS_PLUGINS_DIR_REL "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/Qt6/plugins")
	set(CR_TLS_PLUGINS "$<$<CONFIG:Debug>:${CR_TLS_PLUGINS_DIR_DEBUG}>$<$<NOT:$<CONFIG:Debug>>:${CR_TLS_PLUGINS_DIR_REL}>")
	set(CR_OPENSSL_DIR "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/tools/openssl")
	set(CR_CRYPTO_DLL "${CR_OPENSSL_DIR}/libcrypto-3-${RedComplex_TARGET_ARCHITECTURE}.dll")
	set(CR_SSL_DLL "${CR_OPENSSL_DIR}/libssl-3-${RedComplex_TARGET_ARCHITECTURE}.dll")

	add_custom_command(TARGET CollabRoom POST_BUILD
		COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:CollabRoom>/tls"
		COMMAND ${CMAKE_COMMAND} -E copy_if_different
			"${CR_TLS_PLUGINS}/tls/qopensslbackend$<$<CONFIG:Debug>:d>.dll"
			"${CR_TLS_PLUGINS}/tls/qcertonlybackend$<$<CONFIG:Debug>:d>.dll"
			"$<TARGET_FILE_DIR:CollabRoom>/tls"
		VERBATIM
	)
	if(EXISTS "${CR_CRYPTO_DLL}" AND EXISTS "${CR_SSL_DLL}")
		add_custom_command(TARGET CollabRoom POST_BUILD
			COMMAND ${CMAKE_COMMAND} -E copy_if_different
				"${CR_CRYPTO_DLL}" "${CR_SSL_DLL}"
				"$<TARGET_FILE_DIR:CollabRoom>"
			VERBATIM
		)
	endif()
endif()
