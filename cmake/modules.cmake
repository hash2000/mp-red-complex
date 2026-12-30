
if(NOT ANDROID)
	find_package(OpenGL REQUIRED)
endif()

set(RedComplex_Qt6_Components
	Core
	Gui
	Widgets
	Network
	Xml
	Svg
	Concurrent
	Core5Compat
)
if(NOT ANDROID)
	list(APPEND RedComplex_Qt6_Components OpenGL OpenGLWidgets)
endif()

find_package(Qt6
	REQUIRED COMPONENTS
		${RedComplex_Qt6_Components}
)

qt_standard_project_setup()
message(STATUS "Using Qt version: ${Qt6_VERSION}")

find_package(ZLIB REQUIRED)

find_package(EnTT CONFIG REQUIRED)

find_package(sqlcipher CONFIG REQUIRED)

find_package(OpenSSL REQUIRED)

find_package(unofficial-sodium CONFIG REQUIRED)

find_package(yaml-cpp CONFIG REQUIRED)
