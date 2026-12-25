cmake_minimum_required(VERSION 3.28)
project(epm_crypto VERSION 0.1.0 LANGUAGES CXX)

include(${CMAKE_CURRENT_LIST_DIR}/../../cmake/EpmModule.cmake)

if(NOT TARGET epm::contracts)
  find_package(epm_contracts 0.1 CONFIG REQUIRED)
endif()
find_package(unofficial-sodium CONFIG REQUIRED)

set(epm_crypto_openssl OpenSSL::Crypto)
if(ANDROID)
  find_package(OpenSSL 3.2 REQUIRED COMPONENTS SSL Crypto)

  set(openssl_stub ${CMAKE_CURRENT_BINARY_DIR}/openssl_stub.cpp)
  file(GENERATE OUTPUT "${openssl_stub}" CONTENT "")
  add_library(epm_android_crypto SHARED "${openssl_stub}")
  add_library(epm_android_ssl SHARED "${openssl_stub}")
  add_library(epm::android_crypto ALIAS epm_android_crypto)
  add_library(epm::android_ssl ALIAS epm_android_ssl)
  set_target_properties(epm_android_crypto PROPERTIES OUTPUT_NAME crypto_3 EXPORT_NAME android_crypto)
  set_target_properties(epm_android_ssl PROPERTIES OUTPUT_NAME ssl_3 EXPORT_NAME android_ssl)

  target_include_directories(epm_android_crypto INTERFACE
    $<TARGET_PROPERTY:OpenSSL::Crypto,INTERFACE_INCLUDE_DIRECTORIES>)
  target_link_libraries(epm_android_crypto PRIVATE "$<LINK_LIBRARY:WHOLE_ARCHIVE,OpenSSL::Crypto>")
  # Use only the SSL archive: OpenSSL::SSL would pull in the static crypto archive.
  target_link_libraries(epm_android_ssl PRIVATE
    "$<LINK_LIBRARY:WHOLE_ARCHIVE,$<TARGET_FILE:OpenSSL::SSL>>" epm_android_crypto)
  install(TARGETS epm_android_crypto epm_android_ssl EXPORT epm_crypto_targets)
  set(epm_crypto_openssl epm::android_crypto)
else()
  find_package(OpenSSL 3.2 REQUIRED COMPONENTS Crypto)
endif()

epm_module(crypto
  MODULES
    interface/crypto.cppm
    interface/aead.cppm
    interface/concepts.cppm
    interface/encoding.cppm
    interface/hash.cppm
    interface/init.cppm
    interface/kdf.cppm
    interface/random.cppm
    interface/secret_buffer.cppm
    interface/secret_text.cppm
    interface/sign.cppm
  SOURCES
    source/aead.cpp
    source/encoding.cpp
    source/hash.cpp
    source/init.cpp
    source/kdf.cpp
    source/random.cpp
    source/secret_buffer.cpp
    source/secret_text.cpp
    source/sign.cpp
  TESTS
    tests/aead_test.cpp
    tests/encoding_test.cpp
    tests/hash_test.cpp
    tests/init_test.cpp
    tests/kdf_test.cpp
    tests/random_test.cpp
    tests/secret_buffer_test.cpp
    tests/secret_text_test.cpp
    tests/sign_test.cpp)
target_link_libraries(epm_crypto PUBLIC epm::contracts PRIVATE unofficial-sodium::sodium ${epm_crypto_openssl})

if(BUILD_TESTING)
  target_link_libraries(epm_crypto_tests PRIVATE ${epm_crypto_openssl})

  add_executable(epm_crypto_kdf_benchmark tests/kdf_benchmark.cpp)
  target_link_libraries(epm_crypto_kdf_benchmark PRIVATE epm::crypto)

  if(CMAKE_CXX_FLAGS MATCHES "-fcontracts")
    add_executable(epm_crypto_contract_probe tests/contract_probe.cpp)
    target_link_libraries(epm_crypto_contract_probe PRIVATE epm::crypto)
    foreach(case IN ITEMS derive_key seal open random_index sign wipe)
      add_test(NAME "crypto.contract stops ${case}" COMMAND epm_crypto_contract_probe ${case})
      set_tests_properties("crypto.contract stops ${case}" PROPERTIES PASS_REGULAR_EXPRESSION "contract violation")
    endforeach()
  endif()
endif()
