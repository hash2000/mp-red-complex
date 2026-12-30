message(STATUS "> Build RedComplexLauncher")

set(RedComplexLauncher-Sources
  ${RedComplex_SOURCE_DIR}/src/Executable/RedComplexLauncher
)

file(GLOB SRCS ${RedComplexLauncher-Sources}/*.cpp)

set(RedComplexLauncher-Resources
  ${RedComplexLauncher-Sources}/assets/app_icon.qrc
)

if(WIN32)
  # Значок файла: ресурс 101 в RedComplexLauncher.exe. Ресурс компилируется отдельной
  # командой: правило RC-языка CMake для clang-cl вызывает служебную команду
  # cmake_llvm_rc, недоступную в используемой сборке CMake, и сборка падает
  # на пустом месте. Путь к .ico подставляется абсолютным, иначе компилятор
  # ресурсов ищет его относительно рабочего каталога сборки.
  set(LAUNCHER_ICON_PATH "${RedComplexLauncher-Sources}/assets/icons/red-complex.ico")
  configure_file(
    "${RedComplexLauncher-Sources}/assets/launcher_icon.rc.in"
    "${CMAKE_CURRENT_BINARY_DIR}/launcher_icon.rc"
    @ONLY
  )

  set(LAUNCHER_ICON_RES "${CMAKE_CURRENT_BINARY_DIR}/launcher_icon.res")
  add_custom_command(
    OUTPUT "${LAUNCHER_ICON_RES}"
    COMMAND "${CMAKE_RC_COMPILER}" /fo "${LAUNCHER_ICON_RES}"
      "${CMAKE_CURRENT_BINARY_DIR}/launcher_icon.rc"
    DEPENDS
      "${CMAKE_CURRENT_BINARY_DIR}/launcher_icon.rc"
      "${LAUNCHER_ICON_PATH}"
    COMMENT "Compiling the RedComplexLauncher icon"
    VERBATIM
  )
  set_source_files_properties("${LAUNCHER_ICON_RES}" PROPERTIES
    GENERATED TRUE
    EXTERNAL_OBJECT TRUE
  )
  list(APPEND RedComplexLauncher-Resources "${LAUNCHER_ICON_RES}")
endif()

qt_add_executable(RedComplexLauncher
  ${SRCS}
  ${RedComplexLauncher-Resources}
)

# Обработчик падений лежит рядом с RedComplexLauncher.exe и запускается при старте:
# без него остаётся только внутрипроцессный SEH-фильтр.
if(NOT ANDROID)
  add_dependencies(RedComplexLauncher RedComplexCrashHandler)
endif()

set_target_properties(RedComplexLauncher PROPERTIES AUTOMOC ON)
set_target_properties(RedComplexLauncher PROPERTIES AUTORCC ON)
set_target_properties(RedComplexLauncher PROPERTIES AUTOUIC ON)

if(WIN32)
  # Релизная сборка — GUI-приложение Windows: консоль при запуске не создаётся.
  # В Debug подсистема остаётся консольной, чтобы qDebug() и stdout были видны
  # при отладке. Точку входа WinMain для GUI-сборки даёт Qt6::EntryPointPrivate:
  # Qt6::Core подключает её сам, когда WIN32_EXECUTABLE истинно.
  set_target_properties(RedComplexLauncher PROPERTIES
    WIN32_EXECUTABLE $<NOT:$<CONFIG:Debug>>
  )
endif()

target_link_libraries(RedComplexLauncher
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
    RedComplexBoard
    RedComplexGraphics
    RedComplexEngine
    RedComplexDocumentsUI

    RedComplexTextEditorModule
    RedComplexDocumentsModule

    RedComplexConsoleModule
    RedComplexDatabaseModule
    RedComplexDiagnosticsModule
    RedComplexDirectoryExplorerModule
    RedComplexFetchApiModule
    RedComplexMessagerModule
    RedComplexSystemRouterModule
    RedComplexUsersModule
    RedComplexCollabModule

)

if(WIN32)
  set(OPENSSL_DLL_DIR "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/tools/openssl")
  set(OPENSSL_CRYPTO_DLL "${OPENSSL_DLL_DIR}/libcrypto-3-${RedComplex_TARGET_ARCHITECTURE}.dll")
  set(OPENSSL_SSL_DLL "${OPENSSL_DLL_DIR}/libssl-3-${RedComplex_TARGET_ARCHITECTURE}.dll")

  message (status "OPENSSL_CRYPTO_DLL ${OPENSSL_CRYPTO_DLL}")
  message (status "OPENSSL_SSL_DLL ${OPENSSL_SSL_DLL}")

  add_custom_command(TARGET RedComplexLauncher POST_BUILD
      COMMAND ${CMAKE_COMMAND} -E copy_if_different
          "${OPENSSL_CRYPTO_DLL}"
          "${OPENSSL_SSL_DLL}"
          $<TARGET_FILE_DIR:RedComplexLauncher>
      COMMENT "Copying OpenSSL DLLs from vcpkg"
  )
endif()

if(RedComplex_JPEG_PLUGIN_RUNTIME_DLL)
  add_custom_command(TARGET RedComplexLauncher POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
      "${RedComplex_JPEG_PLUGIN_RUNTIME_DLL}"
      "$<TARGET_FILE_DIR:RedComplexLauncher>"
    VERBATIM
  )
endif()
