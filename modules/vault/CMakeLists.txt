cmake_minimum_required(VERSION 3.28)
project(epm_vault VERSION 0.1.0 LANGUAGES CXX)

include(${CMAKE_CURRENT_LIST_DIR}/../../cmake/EpmModule.cmake)

if(NOT TARGET epm::crypto)
  find_package(epm_crypto 0.1 REQUIRED)
endif()

set(suffix_file "${CMAKE_CURRENT_LIST_DIR}/data/public_suffix_list.dat")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${suffix_file}")
file(SHA256 "${suffix_file}" suffix_hash)
if(NOT suffix_hash STREQUAL "345b0c7d471e62a09bfcee7532832450f0a69bc5d2e9fa240f40bb065f8f1d46")
  message(FATAL_ERROR "Public suffix list changed: ${suffix_hash}")
endif()
file(STRINGS "${suffix_file}" suffix_rules REGEX "^[!*a-z0-9]")
foreach(kind IN ITEMS exact wildcard exception)
  set(rules "${suffix_rules}")
  if(kind STREQUAL "wildcard")
    list(FILTER rules INCLUDE REGEX "^\\*\\.")
    list(TRANSFORM rules REPLACE "^\\*\\." "")
  elseif(kind STREQUAL "exception")
    list(FILTER rules INCLUDE REGEX "^!")
    list(TRANSFORM rules REPLACE "^!" "")
  else()
    list(FILTER rules EXCLUDE REGEX "^[!*]")
  endif()
  list(SORT rules)
  list(REMOVE_DUPLICATES rules)
  list(TRANSFORM rules REPLACE "^(.+)$" "    \"\\1\"sv,")
  string(JOIN "\n" ${kind}_suffixes ${rules})
endforeach()
configure_file(data/suffixes.cppm.in ${PROJECT_BINARY_DIR}/generated/suffixes.cppm @ONLY)

epm_module(vault
  MODULES
    interface/vault.cppm
    interface/backup.cppm
    interface/codec.cppm
    interface/entry.cppm
    interface/file.cppm
    interface/match.cppm
    interface/merge.cppm
    interface/site.cppm
    interface/store.cppm
    source/bytes.cppm
    source/text.cppm
    ${PROJECT_BINARY_DIR}/generated/suffixes.cppm
  SOURCES
    source/backup.cpp
    source/codec.cpp
    source/entry.cpp
    source/file.cpp
    source/match.cpp
    source/merge.cpp
    source/site.cpp
    source/vault.cpp
  TESTS
    tests/backup_test.cpp
    tests/codec_test.cpp
    tests/entry_test.cpp
    tests/file_test.cpp
    tests/match_test.cpp
    tests/merge_test.cpp
    tests/site_test.cpp
    tests/vault_test.cpp)
target_link_libraries(epm_vault PUBLIC epm::crypto)

if(TARGET epm_vault_tests)
  target_compile_definitions(epm_vault_tests PRIVATE EPM_PSL_TEST_FILE="${CMAKE_CURRENT_LIST_DIR}/tests/data/test_psl.txt")
endif()
