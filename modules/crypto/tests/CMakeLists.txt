add_executable(epm_crypto_version_test version_test.cpp)
target_link_libraries(epm_crypto_version_test PRIVATE epm::crypto)
target_compile_definitions(epm_crypto_version_test PRIVATE EPM_CRYPTO_EXPECTED_VERSION="${PROJECT_VERSION}")
add_test(NAME crypto.version COMMAND epm_crypto_version_test)

add_executable(epm_crypto_init_test init_test.cpp)
target_link_libraries(epm_crypto_init_test PRIVATE epm::crypto)
add_test(NAME crypto.init COMMAND epm_crypto_init_test)
