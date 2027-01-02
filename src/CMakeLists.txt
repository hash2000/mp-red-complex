add_subdirectory(Executable)
if(NOT ANDROID)
	add_subdirectory(Content)
else()
	add_subdirectory(Content/ChatClientModule)
endif()
add_subdirectory(Libs)
if(NOT ANDROID)
	add_subdirectory(Servers)
endif()


