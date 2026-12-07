cmake_minimum_required(VERSION 4.1)

project(TestItemsService LANGUAGES CXX)

find_package(Qt6 REQUIRED COMPONENTS Core Test Gui Widgets)

add_executable(TestEngine
    test_command.h
    test_command.cpp
		test_command_context.cpp
    test_context_buffer.cpp
    test_command_parser_command.cpp
    test_command_parsers.cpp
    test_command_parsers_palette.cpp
    test_profile.cpp
    test_launch_options.cpp
    test_configuration_updater.cpp
		test_text_cache.cpp
)

target_include_directories(TestEngine PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/tests
)

target_link_libraries(TestEngine PRIVATE
    Qt6::Core
    Qt6::Test
    Qt6::Gui
    Qt6::Widgets

    RedComplexConsoleModule
		RedComplexTextEditorModule
		RedComplexDatabaseModule
		RedComplexDataStream
		RedComplexEngine
		RedComplexResources
		RedComplexGraphics
)

# Тест проверяет эталонную конфигурацию типов баз: bootstrap.yaml и
# database_types/<имя>.yaml.
target_compile_definitions(TestEngine PRIVATE
    REDCOMPLEX_CONFIGURATIONS_DIR="${CMAKE_SOURCE_DIR}/src/Configurations"
)

add_test(NAME TestEngine COMMAND TestEngine)
