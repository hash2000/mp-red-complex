message(STATUS "> Build Net")

set(Net-Sources
	${RedComplex_SOURCE_DIR}/src/Libs/Net
)

if(NOT DEFINED RedComplex_ENABLE_GNS)
	set(RedComplex_ENABLE_GNS ON)
endif()

file(GLOB_RECURSE SRCS CONFIGURE_DEPENDS ${Net-Sources}/*.cpp)
# GNS-адаптер подключается отдельно: без установленного порта сборка не должна
# падать, контракт и loopback-транспорт от него не зависят.
list(FILTER SRCS EXCLUDE REGEX "/gns/")

qt_add_library(RedComplexNet STATIC
	${SRCS}
)

set_target_properties(RedComplexNet PROPERTIES CMAKE_AUTOMOC ON)

target_include_directories(RedComplexNet
	PUBLIC
		${RedComplex_SOURCE_DIR}/src
)

target_link_libraries(RedComplexNet
	PUBLIC
		Qt6::Core
		Qt6::Network
	PRIVATE
		RedComplexIdentity
)

if(WIN32)
	target_link_libraries(RedComplexNet PRIVATE iphlpapi)
endif()

if(RedComplex_ENABLE_GNS)
	find_package(GameNetworkingSockets CONFIG QUIET)

	if(TARGET GameNetworkingSockets::GameNetworkingSockets)
		set(RedComplex-GNS-Target GameNetworkingSockets::GameNetworkingSockets)
	elseif(TARGET GameNetworkingSockets)
		set(RedComplex-GNS-Target GameNetworkingSockets)
	endif()

	if(RedComplex-GNS-Target)
		file(GLOB GNS-SRCS ${Net-Sources}/gns/*.cpp)
		target_sources(RedComplexNet PRIVATE ${GNS-SRCS})
		target_link_libraries(RedComplexNet PUBLIC ${RedComplex-GNS-Target})
		target_compile_definitions(RedComplexNet PUBLIC REDCOMPLEX_WITH_GNS=1)
		message(STATUS "  GameNetworkingSockets: enabled")
	else()
		message(STATUS "  GameNetworkingSockets: not found, GNS adapter disabled")
	endif()
else()
	message(STATUS "GNS disabled by RedComplex_ENABLE_GNS=OFF")
endif()
