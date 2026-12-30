message(STATUS "> Build Diag")

set(Diag-Sources
	${RedComplex_SOURCE_DIR}/src/Libs/Diag
)

file(GLOB_RECURSE SRCS ${Diag-Sources}/*.cpp)
# Обработчик падений — отдельное приложение, а не часть библиотеки.
list(FILTER SRCS EXCLUDE REGEX "/handler/")

qt_add_library(RedComplexDiag STATIC
	${SRCS}
)

set_target_properties(RedComplexDiag PROPERTIES CMAKE_AUTOMOC ON)

target_link_libraries(RedComplexDiag
	PUBLIC
		Qt6::Core
		Qt6::Network

		ZLIB::ZLIB
)

if(WIN32)
	# MiniDumpWriteDump для аварийных дампов, GetProcessMemoryInfo для метрик.
	target_link_libraries(RedComplexDiag PRIVATE dbghelp psapi)
endif()

if(NOT ANDROID)
# Внешний обработчик падений: отладочный цикл и minidump. Запускается
# приложением при старте; WIN32_EXECUTABLE — без лишнего окна консоли.
qt_add_executable(RedComplexCrashHandler
	${Diag-Sources}/handler/main.cpp
)

target_link_libraries(RedComplexCrashHandler
	PRIVATE
		Qt6::Core
		RedComplexDiag
)

set_target_properties(RedComplexCrashHandler PROPERTIES CMAKE_AUTOMOC ON)

if(WIN32)
	target_link_libraries(RedComplexCrashHandler PRIVATE dbghelp)
	set_target_properties(RedComplexCrashHandler PROPERTIES WIN32_EXECUTABLE TRUE)
endif()
endif()
