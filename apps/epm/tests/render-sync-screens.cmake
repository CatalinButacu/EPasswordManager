set(import_path "${app_build}/render-imports")
file(COPY "${app_build}/Epm" DESTINATION "${import_path}")

# The qmltestrunner has no access to the resources linked into epm_app.
foreach(qmldir IN ITEMS Epm/qmldir Epm/qml/qmldir)
  set(path "${import_path}/${qmldir}")
  file(READ "${path}" contents)
  string(REGEX REPLACE "prefer [^\n]*\n" "" contents "${contents}")
  file(WRITE "${path}" "${contents}")
endforeach()

# The offscreen platform does not implement switching the system color scheme.
set(theme "${import_path}/Epm/qml/Theme.qml")
file(READ "${theme}" contents)
string(REPLACE "readonly property bool dark: Qt.styleHints.colorScheme !== Qt.Light"
  "property bool dark: false" render_theme "${contents}")
if(render_theme STREQUAL contents)
  message(FATAL_ERROR "Could not make the render theme switchable")
endif()
file(WRITE "${theme}" "${render_theme}")

set(ENV{QT_QPA_FONTDIR} "$ENV{WINDIR}/Fonts")
execute_process(
  COMMAND "${qmltestrunner}" -input "${CMAKE_CURRENT_LIST_DIR}/qml"
    -import "${import_path}" -o sync-screens.log,txt
  RESULT_VARIABLE result)
if(NOT result STREQUAL "0")
  if(EXISTS sync-screens.log)
    file(READ sync-screens.log output)
    message("${output}")
  endif()
  message(FATAL_ERROR "Sync screen test exited with ${result}")
endif()
