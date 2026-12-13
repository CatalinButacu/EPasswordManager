cmake_minimum_required(VERSION 3.25)
project(epm_crypto VERSION 0.1.0 LANGUAGES CXX)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

find_package(unofficial-sodium CONFIG REQUIRED)

add_library(epm_crypto STATIC
  source/aead.cpp
  source/init.cpp
  source/kdf.cpp
  source/random.cpp
  source/secret_buffer.cpp
  source/version.cpp)
add_library(epm::crypto ALIAS epm_crypto)

set_target_properties(epm_crypto PROPERTIES
  EXPORT_NAME crypto
  DEBUG_POSTFIX d)

target_include_directories(epm_crypto PUBLIC
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
  $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)
target_compile_features(epm_crypto PUBLIC cxx_std_23)
target_link_libraries(epm_crypto PRIVATE unofficial-sodium::sodium)

target_compile_definitions(epm_crypto PRIVATE EPM_CRYPTO_VERSION="${PROJECT_VERSION}")

set(epm_crypto_cmake_dir ${CMAKE_INSTALL_LIBDIR}/cmake/epm_crypto)

install(TARGETS epm_crypto EXPORT epm_crypto_targets)
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(EXPORT epm_crypto_targets
  NAMESPACE epm::
  FILE epm_cryptoTargets.cmake
  DESTINATION ${epm_crypto_cmake_dir})

configure_package_config_file(package.cmake.in
  ${CMAKE_CURRENT_BINARY_DIR}/epm_cryptoConfig.cmake
  INSTALL_DESTINATION ${epm_crypto_cmake_dir})
write_basic_package_version_file(${CMAKE_CURRENT_BINARY_DIR}/epm_cryptoConfigVersion.cmake
  COMPATIBILITY SameMinorVersion)
install(FILES
  ${CMAKE_CURRENT_BINARY_DIR}/epm_cryptoConfig.cmake
  ${CMAKE_CURRENT_BINARY_DIR}/epm_cryptoConfigVersion.cmake
  DESTINATION ${epm_crypto_cmake_dir})

if(PROJECT_IS_TOP_LEVEL)
  include(CTest)
endif()

if(BUILD_TESTING)
  add_executable(epm_crypto_version_test tests/version_test.cpp)
  target_link_libraries(epm_crypto_version_test PRIVATE epm::crypto)
  target_compile_definitions(epm_crypto_version_test PRIVATE EPM_CRYPTO_EXPECTED_VERSION="${PROJECT_VERSION}")
  add_test(NAME crypto.version COMMAND epm_crypto_version_test)

  add_executable(epm_crypto_init_test tests/init_test.cpp)
  target_link_libraries(epm_crypto_init_test PRIVATE epm::crypto)
  add_test(NAME crypto.init COMMAND epm_crypto_init_test)

  add_executable(epm_crypto_secret_buffer_test tests/secret_buffer_test.cpp)
  target_link_libraries(epm_crypto_secret_buffer_test PRIVATE epm::crypto)
  add_test(NAME crypto.secret_buffer COMMAND epm_crypto_secret_buffer_test)

  add_executable(epm_crypto_random_test tests/random_test.cpp)
  target_link_libraries(epm_crypto_random_test PRIVATE epm::crypto)
  add_test(NAME crypto.random COMMAND epm_crypto_random_test)

  add_executable(epm_crypto_kdf_test tests/kdf_test.cpp)
  target_link_libraries(epm_crypto_kdf_test PRIVATE epm::crypto)
  add_test(NAME crypto.kdf COMMAND epm_crypto_kdf_test)

  add_executable(epm_crypto_aead_test tests/aead_test.cpp)
  target_link_libraries(epm_crypto_aead_test PRIVATE epm::crypto)
  add_test(NAME crypto.aead COMMAND epm_crypto_aead_test)

  add_executable(epm_crypto_kdf_benchmark tests/kdf_benchmark.cpp)
  target_link_libraries(epm_crypto_kdf_benchmark PRIVATE epm::crypto)
endif()
