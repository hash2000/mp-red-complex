cmake_minimum_required(VERSION 4.1)

project(TestChatRoomSync LANGUAGES CXX)

find_package(Qt6 REQUIRED COMPONENTS Core Network Test)

add_executable(TestChatRoomSync
  test_chat_room_sync.cpp
)

set_target_properties(TestChatRoomSync PROPERTIES CMAKE_AUTOMOC ON)

target_include_directories(TestChatRoomSync PRIVATE
  ${CMAKE_SOURCE_DIR}/src
)

target_link_libraries(TestChatRoomSync PRIVATE
  Qt6::Core
  Qt6::Network
  Qt6::Test
  CollabRoomServerCore
  RedComplexCollab
  RedComplexNet
  RedComplexIdentity
  sqlcipher::sqlcipher
)

add_test(NAME TestChatRoomSync COMMAND TestChatRoomSync)
