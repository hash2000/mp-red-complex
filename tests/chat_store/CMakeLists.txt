cmake_minimum_required(VERSION 4.1)
project(TestChatClientStore LANGUAGES CXX)
find_package(Qt6 REQUIRED COMPONENTS Core Test)
add_executable(TestChatClientStore test_chat_client_store.cpp)
set_target_properties(TestChatClientStore PROPERTIES CMAKE_AUTOMOC ON)
target_include_directories(TestChatClientStore PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(TestChatClientStore PRIVATE
  Qt6::Core
  Qt6::Test
  RedComplexChatClientModule
  RedComplexCollab
  sqlcipher::sqlcipher
)
add_test(NAME TestChatClientStore COMMAND TestChatClientStore)
