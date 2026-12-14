cmake_minimum_required(VERSION 3.28)
project(EPasswordManager VERSION 0.1.0 LANGUAGES CXX)

list(APPEND CMAKE_MODULE_PATH ${CMAKE_CURRENT_SOURCE_DIR}/cmake)
include(EpmModules)
include(CTest)

epm_add_module(crypto 0.1)
epm_add_module(vault 0.1)
epm_add_module(health 0.1)

option(EPM_BUILD_APP "Build the Qt app" ON)
if(EPM_BUILD_APP)
  add_subdirectory(apps/epm)
endif()
