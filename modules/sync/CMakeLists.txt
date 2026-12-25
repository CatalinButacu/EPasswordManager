cmake_minimum_required(VERSION 3.28)
project(epm_sync VERSION 0.1.0 LANGUAGES CXX)

include(${CMAKE_CURRENT_LIST_DIR}/../../cmake/EpmModule.cmake)

if(NOT TARGET epm::crypto)
  find_package(epm_crypto 0.1 REQUIRED)
endif()

find_package(nlohmann_json CONFIG REQUIRED)
if(ANDROID)
  set(epm_sync_openssl epm::android_crypto)
else()
  find_package(OpenSSL REQUIRED COMPONENTS Crypto)
  set(epm_sync_openssl OpenSSL::Crypto)
endif()

epm_module(sync
  MODULES
    interface/sync.cppm
    interface/protocol.cppm
    interface/store.cppm
    interface/server.cppm
    interface/lambda.cppm
  SOURCES
    source/protocol.cpp
    source/memory_store.cpp
    source/server.cpp
    source/lambda.cpp
  TESTS
    tests/protocol_test.cpp
    tests/server_test.cpp
    tests/lambda_test.cpp)
target_link_libraries(epm_sync PUBLIC epm::crypto)
target_link_libraries(epm_sync PRIVATE ${epm_sync_openssl} $<BUILD_LOCAL_INTERFACE:nlohmann_json::nlohmann_json>)
if(TARGET epm_sync_tests)
  target_link_libraries(epm_sync_tests PRIVATE nlohmann_json::nlohmann_json)
endif()
