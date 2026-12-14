cmake_minimum_required(VERSION 3.28)
project(epm_crypto VERSION 0.1.0 LANGUAGES CXX)

include(${CMAKE_CURRENT_LIST_DIR}/../../cmake/EpmModule.cmake)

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
target_link_libraries(epm_crypto PRIVATE unofficial-sodium::sodium)

if(BUILD_TESTING)
  add_executable(epm_crypto_kdf_benchmark tests/kdf_benchmark.cpp)
  target_link_libraries(epm_crypto_kdf_benchmark PRIVATE epm::crypto)
endif()
