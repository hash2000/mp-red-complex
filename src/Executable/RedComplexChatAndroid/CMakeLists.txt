message(STATUS "> Build RedComplexChatAndroid (chat-only client)")

qt_add_executable(RedComplexChatAndroid
	main.cpp
	app_resources.qrc
)

set_target_properties(RedComplexChatAndroid PROPERTIES
	AUTOMOC ON
	AUTORCC ON
	AUTOUIC ON
)

target_link_libraries(RedComplexChatAndroid
	PRIVATE
		Qt6::Core
		Qt6::Gui
		Qt6::Widgets
		Qt6::Network
		RedComplexChatClientUi
		RedComplexChatClient
		RedComplexChatStore
		RedComplexUserAuth
		RedComplexChatWidgets
		RedComplexIdentity
)

if(WIN32 AND NOT ANDROID)
	# Хост-сборка Windows: подсистема GUI вне Debug; OpenSSL DLL и плагины Qt
	# (platforms/qwindows и tls/qopensslbackend) рядом с exe — чтобы хост-сборку
	# можно было запускать двойным кликом/из консоли без QT_PLUGIN_PATH.
	set_target_properties(RedComplexChatAndroid PROPERTIES
		WIN32_EXECUTABLE $<NOT:$<CONFIG:Debug>>
	)
	set(OPENSSL_DLL_DIR "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/tools/openssl")
	set(OPENSSL_CRYPTO_DLL "${OPENSSL_DLL_DIR}/libcrypto-3-${RedComplex_TARGET_ARCHITECTURE}.dll")
	set(OPENSSL_SSL_DLL "${OPENSSL_SSL_DIR}/libssl-3-${RedComplex_TARGET_ARCHITECTURE}.dll")
	set(CHAT_QT_PLUGINS_DEBUG "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/debug/Qt6/plugins")
	set(CHAT_QT_PLUGINS_REL "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/Qt6/plugins")
	set(CHAT_QT_PLUGINS "$<$<CONFIG:Debug>:${CHAT_QT_PLUGINS_DEBUG}>$<$<NOT:$<CONFIG:Debug>>:${CHAT_QT_PLUGINS_REL}>")

	add_custom_command(TARGET RedComplexChatAndroid POST_BUILD
		COMMAND ${CMAKE_COMMAND} -E make_directory
			"$<TARGET_FILE_DIR:RedComplexChatAndroid>/tls"
			"$<TARGET_FILE_DIR:RedComplexChatAndroid>/platforms"
		COMMAND ${CMAKE_COMMAND} -E copy_if_different
			"${CHAT_QT_PLUGINS}/tls/qopensslbackend$<$<CONFIG:Debug>:d>.dll"
			"${CHAT_QT_PLUGINS}/tls/qcertonlybackend$<$<CONFIG:Debug>:d>.dll"
			"$<TARGET_FILE_DIR:RedComplexChatAndroid>/tls"
		COMMAND ${CMAKE_COMMAND} -E copy_if_different
			"${CHAT_QT_PLUGINS}/platforms/qwindows$<$<CONFIG:Debug>:d>.dll"
			"$<TARGET_FILE_DIR:RedComplexChatAndroid>/platforms"
		VERBATIM
	)
	if(EXISTS "${OPENSSL_CRYPTO_DLL}" AND EXISTS "${OPENSSL_SSL_DLL}")
		add_custom_command(TARGET RedComplexChatAndroid POST_BUILD
			COMMAND ${CMAKE_COMMAND} -E copy_if_different
				"${OPENSSL_CRYPTO_DLL}" "${OPENSSL_SSL_DLL}"
				"$<TARGET_FILE_DIR:RedComplexChatAndroid>"
			VERBATIM
		)
	endif()
endif()

if(ANDROID)
	# Только Qt for Android: никаких Windows post-build DLL/windeployqt/QT_PLUGIN_PATH/crash-handler.
	set_target_properties(RedComplexChatAndroid PROPERTIES
		QT_ANDROID_PACKAGE_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/android"
		QT_ANDROID_PACKAGE_NAME "ru.hash2000.redcomplex.chat"
	)
	message(STATUS "RedComplexChatAndroid Android ABI: ${ANDROID_ABI}")

	# Единый согласованный механизм упаковки динамического OpenSSL для Qt Network — QT_ANDROID_EXTRA_LIBS.
	if(NOT RedComplex_ANDROID_OPENSSL_DIR OR "${RedComplex_ANDROID_OPENSSL_DIR}" STREQUAL "")
		message(FATAL_ERROR "RedComplexChatAndroid: для Android укажите -DRedComplex_ANDROID_OPENSSL_DIR=<путь к каталогу ABI с libcrypto.so и libssl.so> (упаковка через QT_ANDROID_EXTRA_LIBS; см. docs/mobile-chat/README.md).")
	endif()
	if(NOT EXISTS "${RedComplex_ANDROID_OPENSSL_DIR}/libcrypto.so" OR NOT EXISTS "${RedComplex_ANDROID_OPENSSL_DIR}/libssl.so")
		message(FATAL_ERROR "В RedComplex_ANDROID_OPENSSL_DIR ('${RedComplex_ANDROID_OPENSSL_DIR}') не найдены libcrypto.so и libssl.so для целевого ABI (${ANDROID_ABI}).")
	endif()
	set_target_properties(RedComplexChatAndroid PROPERTIES
		QT_ANDROID_EXTRA_LIBS "${RedComplex_ANDROID_OPENSSL_DIR}/libcrypto.so;${RedComplex_ANDROID_OPENSSL_DIR}/libssl.so"
	)
endif()
