cmake_minimum_required(VERSION 3.28)
project(epm_contracts VERSION 0.1.0 LANGUAGES CXX)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

set(cmake_dir ${CMAKE_INSTALL_LIBDIR}/cmake/epm_contracts)

add_library(epm_contracts INTERFACE)
add_library(epm::contracts ALIAS epm_contracts)
set_target_properties(epm_contracts PROPERTIES EXPORT_NAME contracts)
target_sources(epm_contracts INTERFACE
  FILE_SET HEADERS BASE_DIRS include FILES include/epm/contracts.hpp)
target_link_libraries(epm_contracts INTERFACE $<$<CXX_COMPILER_ID:GNU>:stdc++exp>)

install(TARGETS epm_contracts EXPORT epm_contracts_targets
  FILE_SET HEADERS DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(EXPORT epm_contracts_targets NAMESPACE epm:: FILE epm_contractsTargets.cmake DESTINATION ${cmake_dir})
configure_package_config_file(package.cmake.in ${PROJECT_BINARY_DIR}/epm_contractsConfig.cmake
  INSTALL_DESTINATION ${cmake_dir})
write_basic_package_version_file(${PROJECT_BINARY_DIR}/epm_contractsConfigVersion.cmake
  COMPATIBILITY SameMinorVersion)
install(FILES ${PROJECT_BINARY_DIR}/epm_contractsConfig.cmake ${PROJECT_BINARY_DIR}/epm_contractsConfigVersion.cmake
  DESTINATION ${cmake_dir})
