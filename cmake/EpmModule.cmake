include_guard(GLOBAL)
include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

function(epm_module name)
  cmake_parse_arguments(PARSE_ARGV 1 arg "" "" "SOURCES;TESTS")
  set(target epm_${name})
  set(cmake_dir ${CMAKE_INSTALL_LIBDIR}/cmake/${target})
  set(generated_dir ${PROJECT_BINARY_DIR}/generated)
  configure_file(${CMAKE_CURRENT_FUNCTION_LIST_DIR}/module_version.hpp.in ${generated_dir}/epm/${name}/version.hpp @ONLY)

  add_library(${target} STATIC ${arg_SOURCES})
  add_library(epm::${name} ALIAS ${target})
  set_target_properties(${target} PROPERTIES EXPORT_NAME ${name} DEBUG_POSTFIX d)
  target_include_directories(${target} PUBLIC
    $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include>
    $<BUILD_INTERFACE:${generated_dir}>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)
  target_compile_features(${target} PUBLIC cxx_std_23)

  install(TARGETS ${target} EXPORT ${target}_targets)
  install(DIRECTORY ${PROJECT_SOURCE_DIR}/include/ ${generated_dir}/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
  install(EXPORT ${target}_targets NAMESPACE epm:: FILE ${target}Targets.cmake DESTINATION ${cmake_dir})
  configure_package_config_file(${PROJECT_SOURCE_DIR}/package.cmake.in ${PROJECT_BINARY_DIR}/${target}Config.cmake
    INSTALL_DESTINATION ${cmake_dir})
  write_basic_package_version_file(${PROJECT_BINARY_DIR}/${target}ConfigVersion.cmake COMPATIBILITY SameMinorVersion)
  install(FILES ${PROJECT_BINARY_DIR}/${target}Config.cmake ${PROJECT_BINARY_DIR}/${target}ConfigVersion.cmake
    DESTINATION ${cmake_dir})

  if(PROJECT_IS_TOP_LEVEL)
    include(CTest)
  endif()
  if(NOT BUILD_TESTING)
    return()
  endif()
  if(NOT arg_TESTS)
    return()
  endif()
  find_package(Catch2 3 CONFIG REQUIRED)
  include(Catch)
  add_executable(${target}_tests ${arg_TESTS})
  target_link_libraries(${target}_tests PRIVATE epm::${name} Catch2::Catch2WithMain)
  catch_discover_tests(${target}_tests TEST_PREFIX "${name}.")
endfunction()
