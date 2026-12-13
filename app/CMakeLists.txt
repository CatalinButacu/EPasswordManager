# The Qt Quick app. Same code for Windows and Android (and later Mac and iPad).

find_package(Qt6 6.8 REQUIRED COMPONENTS Quick)
qt_standard_project_setup(REQUIRES 6.8)

qt_add_executable(epm_app main.cpp)

qt_add_qml_module(epm_app
    URI Epm
    VERSION 1.0
    QML_FILES Main.qml)

set_target_properties(epm_app PROPERTIES
    OUTPUT_NAME EPasswordManager
    WIN32_EXECUTABLE ON)          # no console window on Windows

target_link_libraries(epm_app PRIVATE Qt6::Quick epm::core)
epm_set_warnings(epm_app)
