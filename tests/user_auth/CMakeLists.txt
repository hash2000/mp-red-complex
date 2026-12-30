cmake_minimum_required(VERSION 4.1)
project(TestUserAuth LANGUAGES CXX)
find_package(Qt6 REQUIRED COMPONENTS Core Test)
add_executable(TestUserAuth test_user_auth.cpp)
set_target_properties(TestUserAuth PROPERTIES CMAKE_AUTOMOC ON)
target_include_directories(TestUserAuth PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_compile_definitions(TestUserAuth PRIVATE
  RED_TEST_BIP39_WORDLIST="${CMAKE_SOURCE_DIR}/src/Configurations/data/recovery/english.txt"
)
target_link_libraries(TestUserAuth PRIVATE
  Qt6::Core
  Qt6::Test
  RedComplexUserAuth
  RedComplexIdentity
  sqlcipher::sqlcipher
)
add_test(NAME TestUserAuth COMMAND TestUserAuth)
