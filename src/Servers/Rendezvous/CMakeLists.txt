message(STATUS "> Build Rendezvous")

qt_add_executable(Rendezvous
	main.cpp
)

set_target_properties(Rendezvous PROPERTIES CMAKE_AUTOMOC ON)

target_link_libraries(Rendezvous PRIVATE
	Qt6::Core
	Qt6::Network
	RedComplexNet
)
