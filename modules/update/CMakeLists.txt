cmake_minimum_required(VERSION 3.28)
project(epm_update VERSION 0.1.0 LANGUAGES CXX)

include(${CMAKE_CURRENT_LIST_DIR}/../../cmake/EpmModule.cmake)

if(NOT TARGET epm::crypto)
  find_package(epm_crypto 0.1 REQUIRED)
endif()

epm_module(update
  MODULES
    interface/update.cppm
    interface/key_file.cppm
    interface/manifest.cppm
    interface/release.cppm
  SOURCES
    source/key_file.cpp
    source/release.cpp
    source/manifest.cpp
  TESTS
    tests/version_test.cpp
    tests/manifest_test.cpp
    tests/check_test.cpp
    tests/key_file_test.cpp)
target_link_libraries(epm_update PUBLIC epm::crypto)
