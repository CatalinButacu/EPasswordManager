cmake_minimum_required(VERSION 3.28)
project(epm_vault VERSION 0.1.0 LANGUAGES CXX)

include(${CMAKE_CURRENT_LIST_DIR}/../../cmake/EpmModule.cmake)

if(NOT TARGET epm::crypto)
  find_package(epm_crypto 0.1 REQUIRED)
endif()

epm_module(vault
  MODULES
    interface/vault.cppm
    interface/backup.cppm
    interface/codec.cppm
    interface/entry.cppm
    interface/file.cppm
    interface/match.cppm
    interface/merge.cppm
    interface/store.cppm
    source/bytes.cppm
    source/text.cppm
  SOURCES
    source/backup.cpp
    source/codec.cpp
    source/entry.cpp
    source/file.cpp
    source/match.cpp
    source/merge.cpp
    source/vault.cpp
  TESTS
    tests/backup_test.cpp
    tests/codec_test.cpp
    tests/entry_test.cpp
    tests/file_test.cpp
    tests/match_test.cpp
    tests/merge_test.cpp
    tests/vault_test.cpp)
target_link_libraries(epm_vault PUBLIC epm::crypto)
