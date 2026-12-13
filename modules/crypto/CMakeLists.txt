cmake_minimum_required(VERSION 3.25)
project(epm_crypto VERSION 0.1.0 LANGUAGES CXX)

add_library(epm_crypto STATIC src/version.cpp)
add_library(epm::crypto ALIAS epm_crypto)

target_include_directories(epm_crypto PUBLIC include)
target_compile_features(epm_crypto PUBLIC cxx_std_23)

target_compile_definitions(epm_crypto PRIVATE EPM_CRYPTO_VERSION="${PROJECT_VERSION}")

if(PROJECT_IS_TOP_LEVEL)
    include(CTest)
endif()

if(BUILD_TESTING)
    add_subdirectory(tests)
endif()
