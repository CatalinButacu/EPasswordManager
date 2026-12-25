find_package(Qt6 6.12 REQUIRED COMPONENTS Core Gui Network Quick QuickControls2)
find_package(unofficial-nayuki-qr-code-generator CONFIG REQUIRED)
qt_standard_project_setup(REQUIRES 6.12)

set(EPM_UPDATE_PUBLIC_KEY "$ENV{EPM_UPDATE_PUBLIC_KEY}" CACHE STRING "Ed25519 update public key, 64 hex chars")
set(EPM_SYNC_BASE_URL "$ENV{EPM_SYNC_BASE_URL}" CACHE STRING "HTTPS origin for vault synchronization")
if(NOT EPM_UPDATE_PUBLIC_KEY STREQUAL "")
  string(LENGTH "${EPM_UPDATE_PUBLIC_KEY}" update_key_length)
  if(NOT update_key_length EQUAL 64 OR NOT EPM_UPDATE_PUBLIC_KEY MATCHES "^[0-9a-f]+$")
    message(FATAL_ERROR "EPM_UPDATE_PUBLIC_KEY must contain exactly 64 lowercase hex characters")
  endif()
endif()

add_library(epm_app_core STATIC
  include/epm/app/auto_type.hpp
  include/epm/app/entry_model.hpp
  include/epm/app/session.hpp
  include/epm/app/sync_client.hpp
  include/epm/app/sync_view.hpp
  include/epm/app/update_checker.hpp
  source/auto_type.cpp
  source/entry_model.cpp
  source/session.cpp
  source/sync_client.cpp
  source/sync_view.cpp
  source/update_checker.cpp)
if(NOT ANDROID AND NOT IOS)
  target_sources(epm_app_core PRIVATE include/epm/app/instance_guard.hpp source/instance_guard.cpp)
endif()
target_include_directories(epm_app_core PUBLIC include)
target_compile_features(epm_app_core PUBLIC cxx_std_23)
target_compile_definitions(epm_app_core PRIVATE
  EPM_UPDATE_BASE_URL="${epm_update_base_url}"
  EPM_SYNC_BASE_URL="${EPM_SYNC_BASE_URL}"
  EPM_SYNC_TEST_PROFILE=$<BOOL:${EPM_TEST_PROFILE}>
  EPM_UPDATE_ALLOW_LOOPBACK=$<BOOL:${EPM_TEST_PROFILE}>)
if(WIN32)
  target_compile_definitions(epm_app_core PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
endif()
target_link_libraries(epm_app_core PUBLIC Qt6::Core Qt6::Gui Qt6::Network
  PRIVATE epm::crypto epm::vault epm::health epm::sync epm::update
    unofficial::nayuki-qr-code-generator::nayuki-qr-code-generator)

qt_add_executable(epm_app source/main.cpp)
target_compile_definitions(epm_app PRIVATE EPM_TEST_PROFILE=$<BOOL:${EPM_TEST_PROFILE}>)
set_source_files_properties(source/main.cpp PROPERTIES COMPILE_DEFINITIONS
  "EPM_UPDATE_PUBLIC_KEY=\"${EPM_UPDATE_PUBLIC_KEY}\";EPM_APP_VERSION=\"${CMAKE_PROJECT_VERSION}\";EPM_APP_NAME=\"${EPM_INSTALL_NAME}\"")
set_target_properties(epm_app PROPERTIES OUTPUT_NAME EPasswordManager WIN32_EXECUTABLE ON)
if(ANDROID)
  if(PROJECT_VERSION_MINOR GREATER 999 OR PROJECT_VERSION_PATCH GREATER 999)
    message(FATAL_ERROR "Android version minor and patch must not exceed 999")
  endif()
  math(EXPR epm_android_version_code
    "${PROJECT_VERSION_MAJOR} * 1000000 + ${PROJECT_VERSION_MINOR} * 1000 + ${PROJECT_VERSION_PATCH}")
  if(epm_android_version_code LESS 1 OR epm_android_version_code GREATER 2100000000)
    message(FATAL_ERROR "Project version is outside the Android versionCode range")
  endif()

  set(epm_android_package org.epasswordmanager.app)
  if(EPM_TEST_PROFILE)
    string(APPEND epm_android_package ".test")
  endif()
  set(epm_android_sources "${CMAKE_CURRENT_BINARY_DIR}/android-package")
  configure_file(android/AndroidManifest.xml "${epm_android_sources}/AndroidManifest.xml" @ONLY)
  file(GLOB_RECURSE epm_android_files RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}/android"
    CONFIGURE_DEPENDS android/src/* android/res/*)
  foreach(file IN LISTS epm_android_files)
    configure_file("android/${file}" "${epm_android_sources}/${file}" COPYONLY)
  endforeach()

  set_target_properties(epm_app PROPERTIES
    QT_ANDROID_PACKAGE_NAME ${epm_android_package}
    QT_ANDROID_VERSION_NAME ${CMAKE_PROJECT_VERSION}
    QT_ANDROID_VERSION_CODE ${epm_android_version_code}
    QT_ANDROID_PACKAGE_SOURCE_DIR "${epm_android_sources}"
    QT_ANDROID_EXTRA_LIBS "$<TARGET_FILE:epm::android_crypto>;$<TARGET_FILE:epm::android_ssl>")
  target_link_libraries(epm_app PRIVATE epm::android_crypto)
  add_dependencies(epm_app epm::android_ssl)
  qt_import_plugins(epm_app
    EXCLUDE_BY_TYPE qmltooling
    INCLUDE_BY_TYPE platforms Qt6::QAndroidIntegrationPlugin imageformats Qt6::QSvgPlugin)
endif()
set_source_files_properties(qml/Theme.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
qt_add_qml_module(epm_app
  URI Epm
  VERSION 1.0
  QML_FILES
    qml/Theme.qml
    qml/AppButton.qml
    qml/AppField.qml
    qml/Card.qml
    qml/LetterTile.qml
    qml/EntryRow.qml
    qml/EntryView.qml
    qml/Main.qml
    qml/TitleBar.qml
    qml/ResizeEdges.qml
    qml/AutoTypeDialog.qml
    qml/EditPage.qml
    qml/EntriesPage.qml
    qml/ReportPage.qml
    qml/UnlockPage.qml
    qml/AuthenticatorField.qml
    qml/SyncAuthenticator.qml
    qml/SyncCard.qml
    qml/SyncCode.qml
    qml/SyncConfirm.qml
    qml/SyncDevices.qml
    qml/SyncFactorFields.qml
    qml/SyncFormPage.qml
    qml/SyncJoinPage.qml
    qml/SyncPage.qml
  RESOURCES
    qml/icons/lock.svg
    qml/icons/search.svg
    qml/icons/plus.svg
    qml/icons/eye.svg
    qml/icons/eye-off.svg
    qml/icons/copy.svg
    qml/icons/shield.svg
    qml/icons/back.svg
    qml/icons/trash.svg
    qml/icons/minimize.svg
    qml/icons/maximize.svg
    qml/icons/restore.svg
    qml/icons/close.svg
    qml/icons/refresh.svg)
target_link_libraries(epm_app PRIVATE epm_app_core Qt6::Quick Qt6::QuickControls2)
if(NOT ANDROID AND NOT IOS)
  find_package(Qt6 6.12 REQUIRED COMPONENTS Widgets)
  target_link_libraries(epm_app PRIVATE Qt6::Widgets)
endif()

# Phones and tablets get their package from Qt, not from install and CPack.
if(NOT ANDROID AND NOT IOS)
  install(TARGETS epm_app RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR} COMPONENT app)
  qt_generate_deploy_qml_app_script(TARGET epm_app OUTPUT_SCRIPT deploy_script NO_UNSUPPORTED_PLATFORM_ERROR)
  install(SCRIPT ${deploy_script} COMPONENT app)
  set(CMAKE_INSTALL_SYSTEM_RUNTIME_DESTINATION ${CMAKE_INSTALL_BINDIR})
  set(CMAKE_INSTALL_SYSTEM_RUNTIME_COMPONENT app)
  include(InstallRequiredSystemLibraries)
endif()

if(BUILD_TESTING)
  find_package(Catch2 3 CONFIG REQUIRED)
  include(Catch)
  add_executable(epm_app_tests tests/session_test.cpp tests/sync_client_test.cpp tests/update_checker_test.cpp
    $<$<PLATFORM_ID:Windows>:tests/auto_type_test.cpp>)
  if(NOT ANDROID AND NOT IOS)
    target_sources(epm_app_tests PRIVATE tests/instance_guard_test.cpp)
  endif()
  target_link_libraries(epm_app_tests PRIVATE epm_app_core epm::crypto epm::sync epm::update Catch2::Catch2WithMain)
  catch_discover_tests(epm_app_tests TEST_PREFIX "app.")

  if(WIN32 AND TARGET Qt6::qmltestrunner)
    file(MAKE_DIRECTORY "${PROJECT_SOURCE_DIR}/build/renders")
    add_test(NAME app.sync_screens
      COMMAND "${CMAKE_COMMAND}"
        "-Dqmltestrunner=$<TARGET_FILE:Qt6::qmltestrunner>"
        "-Dapp_build=${CMAKE_CURRENT_BINARY_DIR}"
        -P "${PROJECT_SOURCE_DIR}/tests/qml/epm/render-sync-screens.cmake")
    set_tests_properties(app.sync_screens PROPERTIES
      WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}/build/renders"
      ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;QT_SCALE_FACTOR=1")
  endif()
endif()
