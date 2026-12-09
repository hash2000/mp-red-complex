cmake_minimum_required(VERSION 4.1)

project(TestUiZones LANGUAGES CXX)

find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets Test)

add_executable(TestUiZones
    test_ui_zones.cpp
)

target_include_directories(TestUiZones PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/tests
)

target_link_libraries(TestUiZones PRIVATE
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    Qt6::Test

    RedComplexEngine
    RedComplexDocumentsUI
    RedComplexBase
    RedComplexResources
)

# Тест проверяет глиф типа документа из эталонной темы.
target_compile_definitions(TestUiZones PRIVATE
    REDCOMPLEX_CONFIGURATIONS_DIR="${CMAKE_SOURCE_DIR}/src/Configurations"
)

add_test(NAME TestUiZones COMMAND TestUiZones)

# Вкладки документов: правила сортировки/группировки, перетаскивание,
# цвет вкладки и документ системных настроек.
add_executable(TestDocumentTabs
    test_document_tabs.cpp
)

target_include_directories(TestDocumentTabs PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/tests
)

target_link_libraries(TestDocumentTabs PRIVATE
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    Qt6::Test

    RedComplexEngine
    RedComplexDocumentsUI
    RedComplexBase
    RedComplexBaseWidgets
    RedComplexResources
)

add_test(NAME TestDocumentTabs COMMAND TestDocumentTabs)

# Тест проверяет эталонную тему: цвета и глифы вкладок заданы в
# assets/themes/{theme}/documents.yaml.
target_compile_definitions(TestDocumentTabs PRIVATE
    REDCOMPLEX_CONFIGURATIONS_DIR="${CMAKE_SOURCE_DIR}/src/Configurations"
)

# Отступы области чтения документов: assets/themes/{theme}/reading.yaml.
add_executable(TestReadingLayout
    test_reading_layout.cpp
)

target_include_directories(TestReadingLayout PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/tests
)

target_link_libraries(TestReadingLayout PRIVATE
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    Qt6::Test

    RedComplexEngine
    RedComplexDocumentsUI
    RedComplexBase
    RedComplexResources
)

target_compile_definitions(TestReadingLayout PRIVATE
    REDCOMPLEX_CONFIGURATIONS_DIR="${CMAKE_SOURCE_DIR}/src/Configurations"
)

add_test(NAME TestReadingLayout COMMAND TestReadingLayout)

# Панель свойств: сведения о контексте документа (имя и переменные).
add_executable(TestPropertiesPanel
    test_properties_panel.cpp
)

target_include_directories(TestPropertiesPanel PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/tests
)

target_link_libraries(TestPropertiesPanel PRIVATE
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    Qt6::Test

    RedComplexEngine
    RedComplexDocumentsUI
    RedComplexBase
    RedComplexBaseWidgets
    RedComplexResources
)

add_test(NAME TestPropertiesPanel COMMAND TestPropertiesPanel)

add_executable(TestClassManager
    test_class_manager.cpp
)

target_include_directories(TestClassManager PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/tests
)

target_link_libraries(TestClassManager PRIVATE
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    Qt6::Test

    RedComplexEngine
    RedComplexDocumentsUI
    RedComplexBase
    RedComplexResources
)

# Тест читает эталонные yaml-описания прямо из исходников.
target_compile_definitions(TestClassManager PRIVATE
    REDCOMPLEX_CONFIGURATIONS_DIR="${CMAKE_SOURCE_DIR}/src/Configurations"
)

add_test(NAME TestClassManager COMMAND TestClassManager)

# Тест читает правила подсветки прямо из темы в исходниках.
add_executable(TestHighlighters
    test_highlighters.cpp
)

target_include_directories(TestHighlighters PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/tests
)

target_link_libraries(TestHighlighters PRIVATE
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    Qt6::Test

    RedComplexTextEditorModule
    RedComplexEngine
    RedComplexDocumentsUI
    RedComplexBase
    RedComplexResources
    RedComplexDatabaseModule
)

target_compile_definitions(TestHighlighters PRIVATE
    REDCOMPLEX_CONFIGURATIONS_DIR="${CMAKE_SOURCE_DIR}/src/Configurations"
)

add_test(NAME TestHighlighters COMMAND TestHighlighters)

# Прототип виртуального редактора больших файлов.
add_executable(TestPagedTextEditor
    test_paged_text_editor.cpp
)
target_include_directories(TestPagedTextEditor PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/tests
)
target_link_libraries(TestPagedTextEditor PRIVATE
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    Qt6::Test
    Qt6::Core5Compat

    RedComplexTextEditorModule
    RedComplexEngine
    RedComplexDocumentsUI
    RedComplexBase
    RedComplexResources
)
add_test(NAME TestPagedTextEditor COMMAND TestPagedTextEditor)

# Тест подсветки читает эталонные цвета темы и правила языков.
target_compile_definitions(TestPagedTextEditor PRIVATE
    REDCOMPLEX_CONFIGURATIONS_DIR="${CMAKE_SOURCE_DIR}/src/Configurations"
)
