qt_add_library(RedComplexChatStore STATIC
  i_chat_client_store.h
  sqlcipher_chat_client_store.h
  sqlcipher_chat_client_store.cpp
  in_memory_chat_client_store.h
  in_memory_chat_client_store.cpp
)

set_target_properties(RedComplexChatStore PROPERTIES
  CMAKE_AUTOMOC ON
)

target_include_directories(RedComplexChatStore PUBLIC ${RedComplex_SOURCE_DIR}/src)

target_link_libraries(RedComplexChatStore
  PUBLIC
    Qt6::Core
    RedComplexCollab
  PRIVATE
    sqlcipher::sqlcipher
)
