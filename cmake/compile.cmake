
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_CXX_SCAN_FOR_DEPENDENCIES OFF)

# Разбор minidump невозможен без .pdb: Release собирается с отладочной
# информацией в объектных файлах (/Z7), линкер кладёт .pdb рядом с бинарником.
# Debug и так содержит символы, поэтому правило действует только для
# остальных конфигураций.
if(MSVC AND CMAKE_BUILD_TYPE AND NOT CMAKE_BUILD_TYPE STREQUAL "Debug")
	add_compile_options(/Z7)
	add_link_options(/DEBUG)
endif()
