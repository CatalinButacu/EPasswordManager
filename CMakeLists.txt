cmake_minimum_required(VERSION 3.28)
project(EPasswordManager VERSION 0.1.0 LANGUAGES CXX)

list(APPEND CMAKE_MODULE_PATH ${CMAKE_CURRENT_SOURCE_DIR}/cmake)
include(EpmModules)
include(CTest)

# C++ modules must be built and imported with the same thread flag. libsodium adds it on Android.
if(ANDROID)
  add_compile_options(-pthread)
endif()

epm_add_module(contracts 0.1)
epm_add_module(crypto 0.1)
epm_add_module(vault 0.1)
epm_add_module(health 0.1)
epm_add_module(update 0.1)
epm_add_module(sync 0.1)
# The signing tool is for the release machine, not for phones or tablets.
if(NOT ANDROID AND NOT IOS)
  add_subdirectory(apps/epm-sign)
endif()

option(EPM_BUILD_SYNC_SERVER "Build the Linux AWS Lambda sync server" OFF)
if(EPM_BUILD_SYNC_SERVER AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
  add_subdirectory(apps/epm-sync-server)
endif()

option(EPM_BUILD_APP "Build the Qt app" ON)
if(EPM_BUILD_APP)
  add_subdirectory(apps/epm)
  install(FILES LICENSE NOTICE.md DESTINATION . COMPONENT app)
  install(DIRECTORY licenses DESTINATION . COMPONENT app)
  install(FILES modules/health/data/NOTICE.md DESTINATION licenses RENAME EFF-wordlist-NOTICE.md COMPONENT app)

  set(CPACK_PACKAGE_NAME EPasswordManager)
  set(CPACK_PACKAGE_VENDOR EPasswordManager)
  set(CPACK_GENERATOR ZIP)
  set(CPACK_ARCHIVE_COMPONENT_INSTALL ON)
  set(CPACK_COMPONENTS_ALL app)
  set(CPACK_PACKAGE_FILE_NAME EPasswordManager-${PROJECT_VERSION}-windows-x64)
  set(CPACK_ARCHIVE_APP_FILE_NAME ${CPACK_PACKAGE_FILE_NAME})
  include(CPack)
endif()
