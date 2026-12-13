add_executable(epm_crypto_tests version_test.cpp)
target_link_libraries(epm_crypto_tests PRIVATE epm::crypto)
target_compile_definitions(epm_crypto_tests PRIVATE EPM_CRYPTO_EXPECTED_VERSION="${PROJECT_VERSION}")

add_test(NAME crypto.version COMMAND epm_crypto_tests)
