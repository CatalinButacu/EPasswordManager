cmake_minimum_required(VERSION 3.25)

# The single source of the app version (see docs/design/07-build-layout.md).
project(EPasswordManager
    VERSION 0.1.0
    DESCRIPTION "Open-source password manager"
    LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
include(EpmOptions)
include(EpmWarnings)

add_subdirectory(core)

if(EPM_BUILD_APP)
    add_subdirectory(app)
endif()

# CTest: tests run on the build host only, so not for Android.
include(CTest)
if(BUILD_TESTING AND NOT ANDROID)
    add_subdirectory(tests)
endif()
