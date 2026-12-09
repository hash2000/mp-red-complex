message(STATUS "> Build IconGenerator")

# Инструмент сборки ресурсов значка: SVG -> PNG -> ICO. Собирается только по
# требованию (cmake --build <build> --target IconGenerator), в обычную сборку
# приложения не входит.
qt_add_executable(IconGenerator
	main.cpp
)

set_target_properties(IconGenerator PROPERTIES
	EXCLUDE_FROM_ALL TRUE
)

target_link_libraries(IconGenerator
	PRIVATE
		Qt6::Core
		Qt6::Gui
		Qt6::Svg
)
