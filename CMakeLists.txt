cmake_minimum_required(VERSION 3.25)
project(EPasswordManager VERSION 0.1.0 LANGUAGES CXX)

list(APPEND CMAKE_MODULE_PATH ${CMAKE_CURRENT_SOURCE_DIR}/cmake)
include(EpmModules)
include(CTest)

epm_add_module(crypto 0.1)
epm_add_module(vault 0.1)
