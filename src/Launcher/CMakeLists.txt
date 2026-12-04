message(STATUS "> Build Launcher")

set(Launcher-Sources
	${RedComplex_SOURCE_DIR}/src/Launcher
)

file(GLOB_RECURSE SRCS ${Launcher-Sources}/*.cpp)

qt_add_executable(Launcher
	${SRCS}
)

set_target_properties(Launcher PROPERTIES CMAKE_AUTOMOC ON)
set_target_properties(Launcher PROPERTIES CMAKE_AUTORCC ON)
set_target_properties(Launcher PROPERTIES CMAKE_AUTOUIC ON)

if(WIN32)
	# Релизная сборка — GUI-приложение Windows: консоль при запуске не создаётся.
	# В Debug подсистема остаётся консольной, чтобы qDebug() и stdout были видны
	# при отладке. Точку входа WinMain для GUI-сборки даёт Qt6::EntryPointPrivate:
	# Qt6::Core подключает её сам, когда WIN32_EXECUTABLE истинно.
	set_target_properties(Launcher PROPERTIES
		WIN32_EXECUTABLE $<NOT:$<CONFIG:Debug>>
	)
endif()

target_link_libraries(Launcher
	PRIVATE
		Qt6::Core
		Qt6::Gui
		Qt6::Widgets
		Qt6::OpenGL
		Qt6::OpenGLWidgets
		Qt6::Network
		Qt6::Xml

		RedComplexBase
		RedComplexBaseWidgets
		RedComplexGraphics
		RedComplexEngine

		RedComplexTextEditorModule

		RedComplexConsoleModule
		RedComplexDatabaseModule
		RedComplexDirectoryExplorerModule
		RedComplexFetchApiModule
		RedComplexMessagerModule
		RedComplexSystemRouterModule
		RedComplexUsersModule

)

if(WIN32)
	set(OPENSSL_DLL_DIR "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/tools/openssl")
	set(OPENSSL_CRYPTO_DLL "${OPENSSL_DLL_DIR}/libcrypto-3-${RedComplex_TARGET_ARCHITECTURE}.dll")
	set(OPENSSL_SSL_DLL "${OPENSSL_DLL_DIR}/libssl-3-${RedComplex_TARGET_ARCHITECTURE}.dll")

	message (status "OPENSSL_CRYPTO_DLL ${OPENSSL_CRYPTO_DLL}")
	message (status "OPENSSL_SSL_DLL ${OPENSSL_SSL_DLL}")

	add_custom_command(TARGET Launcher POST_BUILD
			COMMAND ${CMAKE_COMMAND} -E copy_if_different
					"${OPENSSL_CRYPTO_DLL}"
					"${OPENSSL_SSL_DLL}"
					$<TARGET_FILE_DIR:Launcher>
			COMMENT "Copying OpenSSL DLLs from vcpkg"
	)
endif()
