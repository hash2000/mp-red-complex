qt_add_library(RedComplexUserAuth STATIC
  auth_kdf.h
  auth_kdf.cpp
  crypto_extensions.h
  crypto_extensions.cpp
  user_auth_service.h
  user_auth_service.cpp
)

set_target_properties(RedComplexUserAuth PROPERTIES
  CMAKE_AUTOMOC ON
  CMAKE_AUTORCC ON
)

target_include_directories(RedComplexUserAuth PUBLIC ${RedComplex_SOURCE_DIR}/src)

target_link_libraries(RedComplexUserAuth
  PUBLIC
    Qt6::Core
    RedComplexIdentity
  PRIVATE
    RedComplexBase
    RedComplexResources
    unofficial-sodium::sodium
)
target_include_directories(RedComplexUserAuth PRIVATE ${SODIUM_INCLUDE_DIRS})
