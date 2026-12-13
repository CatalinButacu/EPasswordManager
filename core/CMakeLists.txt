# epm::core — plain C++20. No Qt. No OS headers.

configure_file(include/epm/config.h.in
               "${CMAKE_CURRENT_BINARY_DIR}/include/epm/config.h")

add_library(epm_core STATIC
    src/version.cpp)
add_library(epm::core ALIAS epm_core)

target_include_directories(epm_core PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
    "${CMAKE_CURRENT_BINARY_DIR}/include")

target_compile_features(epm_core PUBLIC cxx_std_20)
epm_set_warnings(epm_core)
