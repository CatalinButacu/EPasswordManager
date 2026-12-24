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

set(common_file ${CMAKE_CURRENT_LIST_DIR}/data/common_passwords.txt)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${common_file})
file(SHA256 ${common_file} common_hash)
if(NOT common_hash STREQUAL "68782d6a4a19a4768d5f15dd66bd534e7a33055cc755411e33f16d18c50fdcce")
  message(FATAL_ERROR "SecLists common password list changed: ${common_hash}")
endif()
file(STRINGS ${common_file} common_passwords)
list(FILTER common_passwords INCLUDE REGEX "^[a-z0-9]+$")
list(SORT common_passwords)
list(REMOVE_DUPLICATES common_passwords)
list(LENGTH common_passwords common_count)
list(TRANSFORM common_passwords REPLACE "^(.+)$" "    \"\\1\",")
string(JOIN "\n" common_entries ${common_passwords})
configure_file(data/common.cppm.in ${PROJECT_BINARY_DIR}/generated/common.cppm @ONLY)

epm_module(health
  MODULES
    interface/health.cppm
    interface/generator.cppm
    interface/master.cppm
    interface/passphrase.cppm
    interface/report.cppm
    ${PROJECT_BINARY_DIR}/generated/wordlist.cppm
    ${PROJECT_BINARY_DIR}/generated/common.cppm
  SOURCES
    source/generator.cpp
    source/master.cpp
    source/passphrase.cpp
    source/report.cpp
  TESTS
    tests/generator_test.cpp
    tests/master_test.cpp
    tests/passphrase_test.cpp
    tests/report_test.cpp)
target_link_libraries(epm_health PUBLIC epm::vault)
