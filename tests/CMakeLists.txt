cmake_minimum_required(VERSION 4.1)

project(RedComplexTests LANGUAGES CXX)

find_package(Qt6 REQUIRED COMPONENTS Core Test)

# Моковый IItemsDataProvider для тестов (общий для всех тестов)
set(Test-Mocks
    mock_items_data_provider.h
    mock_items_data_provider.cpp
)

# Поддиректории с тестами
add_subdirectory(interaction)
add_subdirectory(board)
add_subdirectory(collab_whiteboard)
add_subdirectory(items_service)
add_subdirectory(inventories_service)
add_subdirectory(engine)
add_subdirectory(ui)
add_subdirectory(feed)
add_subdirectory(basewidgets)
add_subdirectory(diag)
add_subdirectory(identity)
add_subdirectory(net)
add_subdirectory(replica)
add_subdirectory(collab)
add_subdirectory(tcp)
add_subdirectory(chat)
add_subdirectory(user_auth)
add_subdirectory(chat_store)
add_subdirectory(chat_client)
add_subdirectory(chat_client_ui)
add_subdirectory(users)

# Включаем тесты в CTest
enable_testing()
add_test(NAME TestDatabasesService COMMAND TestDatabasesService)
add_test(NAME TestLazyNodesDataProviderDb COMMAND TestLazyNodesDataProviderDb)
add_test(NAME TestDatabaseBackup COMMAND TestDatabaseBackup)
add_test(NAME TestDatabaseQuery COMMAND TestDatabaseQuery)
add_test(NAME TestSystemRouter COMMAND TestSystemRouter)
add_test(NAME TestSystemRouterDb COMMAND TestSystemRouterDb)
add_test(NAME TestFetchApi COMMAND TestFetchApi)
add_test(NAME TestDocumentsModule COMMAND TestDocumentsModule)
add_test(NAME TestDirectoryExplorer COMMAND TestDirectoryExplorer)
add_test(NAME TestBufferCommands COMMAND TestBufferCommands)
add_test(NAME TestContextCommands COMMAND TestContextCommands)
add_test(NAME TestDiagnostics COMMAND TestDiagnostics)
# TestIdentity, TestNet, TestReplica, TestCollab и TestUsers регистрируются
# в своих подкаталогах (tests/identity и др.); повторная регистрация здесь
# давала в ctest по два теста с одним именем.

# Цель для запуска всех тестов
add_custom_target(run_tests
    COMMAND ${CMAKE_CTEST_COMMAND} --output-on-failure
    DEPENDS TestInteraction TestBoard TestCollabWhiteboard TestItemsService TestInventoriesService TestEngine TestDatabasesService TestDatabaseBackup TestDatabaseQuery TestUiZones TestDocumentTabs TestReadingLayout TestPropertiesPanel TestClassManager TestHighlighters TestPagedTextEditor TestLazyTreeView TestLazyTreeWidget TestLazyNodesDataProviderDb TestSystemRouter TestSystemRouterDb TestFetchApi TestDocumentsModule TestDirectoryExplorer TestBufferCommands TestContextCommands TestDiag TestDiagnostics TestIdentity TestNet TestReplica TestCollab TestCollabNetwork TestTcpTransport TestChatRoomSync TestUserAuth TestChatClientStore TestUsers TestChatWidgets TestChatClient TestChatClientUi TestCollabBridge
    WORKING_DIRECTORY ${CMAKE_BINARY_DIR}
)
