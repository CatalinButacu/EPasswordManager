cmake_minimum_required(VERSION 3.28)
project(epm_crypto VERSION 0.1.0 LANGUAGES CXX)

include(${CMAKE_CURRENT_LIST_DIR}/../../cmake/EpmModule.cmake)

if(NOT TARGET epm::contracts)
  find_package(epm_contracts 0.1 CONFIG REQUIRED)
endif()
find_package(unofficial-sodium CONFIG REQUIRED)

epm_module(crypto
  MODULES
    interface/crypto.cppm
    interface/aead.cppm
    interface/concepts.cppm
    interface/init.cppm
    interface/kdf.cppm
    interface/random.cppm
    interface/secret_buffer.cppm
    interface/secret_text.cppm
  SOURCES
    source/aead.cpp
    source/init.cpp
    source/kdf.cpp
    source/random.cpp
    source/secret_buffer.cpp
    source/secret_text.cpp
  TESTS
    tests/aead_test.cpp
    tests/init_test.cpp
    tests/kdf_test.cpp
    tests/random_test.cpp
    tests/secret_buffer_test.cpp
    tests/secret_text_test.cpp)
target_link_libraries(epm_crypto PUBLIC epm::contracts PRIVATE unofficial-sodium::sodium)

if(BUILD_TESTING)
  add_executable(epm_crypto_kdf_benchmark tests/kdf_benchmark.cpp)
  target_link_libraries(epm_crypto_kdf_benchmark PRIVATE epm::crypto)

  if(CMAKE_CXX_FLAGS MATCHES "-fcontracts")
    add_executable(epm_crypto_kdf_contract_probe tests/kdf_contract_probe.cpp)
    target_link_libraries(epm_crypto_kdf_contract_probe PRIVATE epm::crypto)
    add_test(NAME "crypto.too low cost stops derive_key" COMMAND epm_crypto_kdf_contract_probe)
    set_tests_properties("crypto.too low cost stops derive_key" PROPERTIES PASS_REGULAR_EXPRESSION "contract violation")
  endif()
endif()
