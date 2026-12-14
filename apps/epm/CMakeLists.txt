find_package(Qt6 6.8 REQUIRED COMPONENTS Core Gui Quick QuickControls2)
qt_standard_project_setup(REQUIRES 6.8)

add_library(epm_app_core STATIC
  include/epm/app/entry_model.hpp
  include/epm/app/session.hpp
  source/entry_model.cpp
  source/session.cpp)
target_include_directories(epm_app_core PUBLIC include)
target_compile_features(epm_app_core PUBLIC cxx_std_23)
target_link_libraries(epm_app_core PUBLIC Qt6::Core Qt6::Gui PRIVATE epm::crypto epm::vault epm::health)

qt_add_executable(epm_app source/main.cpp)
set_target_properties(epm_app PROPERTIES OUTPUT_NAME EPasswordManager WIN32_EXECUTABLE ON)
qt_add_qml_module(epm_app
  URI Epm
  VERSION 1.0
  QML_FILES
    qml/Main.qml
    qml/EditPage.qml
    qml/EntriesPage.qml
    qml/ReportPage.qml
    qml/UnlockPage.qml)
target_link_libraries(epm_app PRIVATE epm_app_core Qt6::Quick Qt6::QuickControls2)

if(BUILD_TESTING)
  find_package(Catch2 3 CONFIG REQUIRED)
  include(Catch)
  add_executable(epm_app_tests tests/session_test.cpp)
  target_link_libraries(epm_app_tests PRIVATE epm_app_core Catch2::Catch2WithMain)
  catch_discover_tests(epm_app_tests TEST_PREFIX "app.")
endif()
