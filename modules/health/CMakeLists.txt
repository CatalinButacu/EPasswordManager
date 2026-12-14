cmake_minimum_required(VERSION 3.28)
project(epm_health VERSION 0.1.0 LANGUAGES CXX)

include(${CMAKE_CURRENT_LIST_DIR}/../../cmake/EpmModule.cmake)

if(NOT TARGET epm::vault)
  find_package(epm_vault 0.1 REQUIRED)
endif()

set(wordlist_file ${CMAKE_CURRENT_LIST_DIR}/data/eff_large_wordlist.txt)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${wordlist_file})
file(SHA256 ${wordlist_file} wordlist_hash)
if(NOT wordlist_hash STREQUAL "addd35536511597a02fa0a9ff1e5284677b8883b83e986e43f15a3db996b903e")
  message(FATAL_ERROR "EFF word list changed: ${wordlist_hash}")
endif()
file(READ ${wordlist_file} words)
string(APPEND words "\n")
string(REGEX REPLACE "[1-6]+\t([a-z-]+)\r?\n" "\"\\1\",\n" words "${words}")
configure_file(data/wordlist.cppm.in ${PROJECT_BINARY_DIR}/generated/wordlist.cppm @ONLY)

epm_module(health
  MODULES
    interface/health.cppm
    interface/generator.cppm
    interface/passphrase.cppm
    interface/report.cppm
    ${PROJECT_BINARY_DIR}/generated/wordlist.cppm
  SOURCES
    source/generator.cpp
    source/passphrase.cpp
    source/report.cpp
  TESTS
    tests/generator_test.cpp
    tests/passphrase_test.cpp
    tests/report_test.cpp)
target_link_libraries(epm_health PUBLIC epm::vault)
